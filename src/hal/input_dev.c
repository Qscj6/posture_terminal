#include "hal/input_dev.h"
#include "core/types.h"
#include "common/log.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <poll.h>
#include <time.h>
#include <sys/ioctl.h>
#include <linux/input.h>

/*
 * 真实输入后端（只编进 ARM 版）
 *
 * 触摸解析（Linux 多点触摸协议 B，ft5x06 / gt9147 驱动都是这套）：
 *   按下： ABS_MT_SLOT n -> ABS_MT_TRACKING_ID >=0 -> ABS_MT_POSITION_X/Y -> SYN_REPORT
 *   抬起： ABS_MT_SLOT n -> ABS_MT_TRACKING_ID -1 -> SYN_REPORT
 * 每个 SYN_REPORT 时比较"当前所有槽位是否有手指"和"上次已上报状态"，
 * 产生 TOUCH_DOWN / TOUCH_MOVE / TOUCH_UP 三种高层事件（UI 只关心单点点击）。
 */

static int64_t indev_now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
}

static int name_matches_touch(const char *name)
{
    static const char *keys[] = { "ft5", "ft6", "gt9", "goodix", "edt", "ep0", "touch", "atk" };
    size_t i;

    for (i = 0; i < sizeof(keys) / sizeof(keys[0]); i++) {
        if (strcasestr(name, keys[i])) return 1;
    }
    return 0;
}

static int touch_try_open(const char *path, char *name_out, size_t name_len)
{
    int fd = open(path, O_RDONLY | O_NONBLOCK | O_CLOEXEC);

    if (fd < 0) return -1;
    memset(name_out, 0, name_len);
    if (ioctl(fd, EVIOCGNAME(name_len - 1), name_out) < 0) {
        close(fd);
        return -1;
    }
    return fd;
}

static int open_touch(input_dev_t *dev, const char *path)
{
    char node[64];
    char name[64];
    int i, fd;

    if (path && path[0]) {
        fd = touch_try_open(path, name, sizeof(name));
        if (fd < 0) {
            LOGE("input: cannot open touch device %s: %s", path, strerror(errno));
            return -1;
        }
        snprintf(dev->touch_name, sizeof(dev->touch_name), "%s", name);
        LOGI("input: touch device %s [%s] (forced)", path, name);
        return fd;
    }

    for (i = 0; i < 16; i++) {
        snprintf(node, sizeof(node), "/dev/input/event%d", i);
        if (access(node, F_OK) != 0) continue;

        fd = touch_try_open(node, name, sizeof(name));
        if (fd < 0) continue;

        if (name_matches_touch(name)) {
            snprintf(dev->touch_name, sizeof(dev->touch_name), "%s", name);
            LOGI("input: touch device %s [%s]", node, name);
            return fd;
        }
        close(fd);
    }
    return -1;
}

static void query_abs_range(int fd, input_dev_t *dev)
{
    struct input_absinfo ai;

    memset(&ai, 0, sizeof(ai));
    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_X), &ai) == 0) {
        dev->abs_x_min = ai.minimum;
        dev->abs_x_max = ai.maximum;
    }
    memset(&ai, 0, sizeof(ai));
    if (ioctl(fd, EVIOCGABS(ABS_MT_POSITION_Y), &ai) == 0) {
        dev->abs_y_min = ai.minimum;
        dev->abs_y_max = ai.maximum;
    }
    if (dev->abs_x_max <= dev->abs_x_min) {
        dev->abs_x_min = 0;
        dev->abs_x_max = APP_SCREEN_W - 1;
    }
    if (dev->abs_y_max <= dev->abs_y_min) {
        dev->abs_y_min = 0;
        dev->abs_y_max = APP_SCREEN_H - 1;
    }
    LOGI("input: touch abs range x[%d..%d] y[%d..%d]",
         dev->abs_x_min, dev->abs_x_max, dev->abs_y_min, dev->abs_y_max);
}

static void touch_map(const input_dev_t *dev, int rx, int ry, int *sx, int *sy)
{
    int xmin = dev->abs_x_min, xmax = dev->abs_x_max;
    int ymin = dev->abs_y_min, ymax = dev->abs_y_max;
    int x, y;

    if (dev->touch_swap) {
        int t;
        t = rx; rx = ry; ry = t;
        t = xmin; xmin = ymin; ymin = t;
        t = xmax; xmax = ymax; ymax = t;
    }

    x = (rx - xmin) * (APP_SCREEN_W - 1) / (xmax - xmin);
    y = (ry - ymin) * (APP_SCREEN_H - 1) / (ymax - ymin);
    if (x < 0) x = 0;
    if (x >= APP_SCREEN_W) x = APP_SCREEN_W - 1;
    if (y < 0) y = 0;
    if (y >= APP_SCREEN_H) y = APP_SCREEN_H - 1;

    if (dev->touch_flip_x) x = APP_SCREEN_W - 1 - x;
    if (dev->touch_flip_y) y = APP_SCREEN_H - 1 - y;

    *sx = x;
    *sy = y;
}

static void pending_push(input_dev_t *dev, indev_ev_type_t type, int x, int y)
{
    int tail;

    if (dev->pend_count >= INDEV_PENDING_MAX) return;
    tail = (dev->pend_head + dev->pend_count) % INDEV_PENDING_MAX;
    dev->pending[tail].type = type;
    dev->pending[tail].x = x;
    dev->pending[tail].y = y;
    dev->pend_count++;
}

static int pending_pop(input_dev_t *dev, indev_event_t *ev)
{
    if (dev->pend_count <= 0) return 0;
    *ev = dev->pending[dev->pend_head];
    dev->pend_head = (dev->pend_head + 1) % INDEV_PENDING_MAX;
    dev->pend_count--;
    return 1;
}

/* 一个 SYN_REPORT 到达：比较槽位状态与已上报状态，产生高层事件 */
static void touch_sync(input_dev_t *dev)
{
    int i, active_slot = -1;
    int sx, sy;

    for (i = 0; i < INDEV_MAX_SLOTS; i++) {
        if (dev->slot_active[i]) {
            active_slot = i;
            break;
        }
    }

    if (active_slot >= 0) {
        touch_map(dev, dev->slot_raw_x[active_slot], dev->slot_raw_y[active_slot], &sx, &sy);
        if (!dev->emitted_active) {
            dev->emitted_active = 1;
            dev->emitted_x = sx;
            dev->emitted_y = sy;
            pending_push(dev, INDEV_EV_TOUCH_DOWN, sx, sy);
        } else if (sx != dev->emitted_x || sy != dev->emitted_y) {
            dev->emitted_x = sx;
            dev->emitted_y = sy;
            pending_push(dev, INDEV_EV_TOUCH_MOVE, sx, sy);
        }
    } else if (dev->emitted_active) {
        dev->emitted_active = 0;
        pending_push(dev, INDEV_EV_TOUCH_UP, dev->emitted_x, dev->emitted_y);
    }
}

static void handle_touch_event(input_dev_t *dev, const struct input_event *ie)
{
    switch (ie->type) {
    case EV_ABS:
        switch (ie->code) {
        case ABS_MT_SLOT:
            dev->cur_slot = (ie->value >= 0 && ie->value < INDEV_MAX_SLOTS) ? ie->value : 0;
            break;
        case ABS_MT_TRACKING_ID:
            if (dev->cur_slot < INDEV_MAX_SLOTS) {
                dev->slot_active[dev->cur_slot] = (ie->value >= 0) ? 1 : 0;
            }
            break;
        case ABS_MT_POSITION_X:
            if (dev->cur_slot < INDEV_MAX_SLOTS) {
                dev->slot_raw_x[dev->cur_slot] = ie->value;
            }
            break;
        case ABS_MT_POSITION_Y:
            if (dev->cur_slot < INDEV_MAX_SLOTS) {
                dev->slot_raw_y[dev->cur_slot] = ie->value;
            }
            break;
        default:
            break;
        }
        break;
    case EV_SYN:
        if (ie->code == SYN_REPORT) touch_sync(dev);
        break;
    default:
        break;
    }
}

static void read_touch(input_dev_t *dev)
{
    struct input_event evs[16];

    for (;;) {
        ssize_t n = read(dev->touch_fd, evs, sizeof(evs));
        int cnt, i;

        if (n <= 0) break;
        cnt = (int)(n / (ssize_t)sizeof(struct input_event));
        for (i = 0; i < cnt; i++) {
            handle_touch_event(dev, &evs[i]);
        }
        if (dev->pend_count >= INDEV_PENDING_MAX) break;
    }
}

int input_dev_open(input_dev_t *dev,
                   int enable_touch, const char *touch_path,
                   int touch_swap, int touch_flip_x, int touch_flip_y)
{
    memset(dev, 0, sizeof(*dev));
    dev->key_fd = -1;
    dev->touch_fd = -1;
    dev->touch_swap = touch_swap;
    dev->touch_flip_x = touch_flip_x;
    dev->touch_flip_y = touch_flip_y;
    dev->abs_x_min = 0;
    dev->abs_x_max = APP_SCREEN_W - 1;
    dev->abs_y_min = 0;
    dev->abs_y_max = APP_SCREEN_H - 1;

    dev->key_fd = open("/dev/imx6uirq", O_RDWR | O_NONBLOCK | O_CLOEXEC);
    if (dev->key_fd < 0) {
        LOGW("input: open /dev/imx6uirq failed: %s", strerror(errno));
    }

    if (enable_touch) {
        dev->touch_fd = open_touch(dev, touch_path);
        if (dev->touch_fd >= 0) {
            dev->touch_ok = 1;
            query_abs_range(dev->touch_fd, dev);
        } else {
            LOGW("input: touch device not found, running without touch");
        }
    }

    if (dev->key_fd < 0 && !dev->touch_ok) {
        LOGE("input: neither key0 nor touch available");
        return -1;
    }
    return 0;
}

void input_dev_close(input_dev_t *dev)
{
    if (dev->key_fd >= 0) {
        close(dev->key_fd);
        dev->key_fd = -1;
    }
    if (dev->touch_fd >= 0) {
        close(dev->touch_fd);
        dev->touch_fd = -1;
    }
    dev->touch_ok = 0;
}

int input_dev_wait(input_dev_t *dev, indev_event_t *ev, int timeout_ms)
{
    int64_t deadline;

    if (pending_pop(dev, ev)) return 1;

    deadline = indev_now_ms() + (timeout_ms > 0 ? timeout_ms : 0);

    for (;;) {
        int64_t now;
        int remain;

        /* 1. 触摸：先读掉已有的事件 */
        if (dev->touch_fd >= 0) {
            read_touch(dev);
            if (pending_pop(dev, ev)) return 1;
        }

        /* 2. KEY0：非阻塞读，返回 0 且 k==1 表示一次完整按键 */
        if (dev->key_fd >= 0) {
            uint8_t k = 0;
            if (read(dev->key_fd, &k, 1) == 0 && k == 1) {
                ev->type = INDEV_EV_KEY0;
                ev->x = 0;
                ev->y = 0;
                return 1;
            }
        }

        now = indev_now_ms();
        remain = (int)(deadline - now);
        if (remain <= 0) return 0;

        if (dev->touch_fd >= 0) {
            struct pollfd pfd;
            int rc;
            int wait = remain > 10 ? 10 : remain;   /* 最多 10ms 醒一次去轮询 KEY0 */

            pfd.fd = dev->touch_fd;
            pfd.events = POLLIN;
            pfd.revents = 0;
            rc = poll(&pfd, 1, wait);
            if (rc < 0) {
                if (errno == EINTR) continue;
                return -1;
            }
            if (rc > 0 && (pfd.revents & (POLLERR | POLLHUP | POLLNVAL))) {
                return -1;
            }
            /* POLLIN 在下一轮开头 read_touch 里处理 */
        } else {
            int wait = remain > 10 ? 10 : remain;
            usleep((useconds_t)(wait * 1000));
        }
    }
}

int input_dev_has_key(const input_dev_t *dev)
{
    return dev->key_fd >= 0;
}

int input_dev_has_touch(const input_dev_t *dev)
{
    return dev->touch_ok ? 1 : 0;
}

const char *input_dev_touch_name(const input_dev_t *dev)
{
    return dev->touch_name;
}
