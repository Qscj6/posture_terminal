#include "hal/input_dev.h"
#include "core/types.h"
#include "common/log.h"
#include "sim/sim_ctrl.h"

#include <stdio.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <termios.h>

/*
 * PC 仿真输入后端（只编进 make host 版本）
 *
 * 用终端键盘模拟输入：
 *   1 / 2 / 3  -> 在顶栏三个页签中心产生一次 TOUCH_DOWN + TOUCH_UP
 *   space      -> 在内容区中心 (512, 330) 产生一次点击（体感页：开始/继续）
 *   k / K      -> 产生一次 KEY0
 *   l          -> 仿真 AP3216C 切换光照档位（normal/bright/mid/dark）
 *   w          -> 仿真 AP3216C 挥手脉冲（PS 接近）
 *   s          -> 仿真 ICM20608 晃动尖峰
 *   z / x / c  -> 在 SYSTEM 页三个按钮中心产生点击（校准/测试蜂鸣器/测试红灯）
 * 按下即生效（把 stdin 切到非规范模式并关回显），退出时恢复终端设置。
 */

static struct termios g_saved_tio;
static int g_tio_saved;
static int g_stdin_flags = -1;

static void stdin_setup(void)
{
    struct termios t;

    g_stdin_flags = fcntl(STDIN_FILENO, F_GETFL, 0);
    if (g_stdin_flags >= 0) {
        fcntl(STDIN_FILENO, F_SETFL, g_stdin_flags | O_NONBLOCK);
    }

    if (isatty(STDIN_FILENO) && tcgetattr(STDIN_FILENO, &g_saved_tio) == 0) {
        t = g_saved_tio;
        t.c_lflag &= (tcflag_t)~(ICANON | ECHO);
        t.c_cc[VMIN] = 0;
        t.c_cc[VTIME] = 0;
        if (tcsetattr(STDIN_FILENO, TCSANOW, &t) == 0) {
            g_tio_saved = 1;
        }
    }
}

static void stdin_restore(void)
{
    if (g_tio_saved) {
        tcsetattr(STDIN_FILENO, TCSANOW, &g_saved_tio);
        g_tio_saved = 0;
    }
    if (g_stdin_flags >= 0) {
        fcntl(STDIN_FILENO, F_SETFL, g_stdin_flags);
        g_stdin_flags = -1;
    }
}

static void sim_push(input_dev_t *dev, indev_ev_type_t type, int x, int y)
{
    int tail;

    if (dev->pend_count >= INDEV_PENDING_MAX) return;
    tail = (dev->pend_head + dev->pend_count) % INDEV_PENDING_MAX;
    dev->pending[tail].type = type;
    dev->pending[tail].x = x;
    dev->pending[tail].y = y;
    dev->pend_count++;
}

static int sim_pop(input_dev_t *dev, indev_event_t *ev)
{
    if (dev->pend_count <= 0) return 0;
    *ev = dev->pending[dev->pend_head];
    dev->pend_head = (dev->pend_head + 1) % INDEV_PENDING_MAX;
    dev->pend_count--;
    return 1;
}

int input_dev_open(input_dev_t *dev,
                   int enable_touch, const char *touch_path,
                   int touch_swap, int touch_flip_x, int touch_flip_y)
{
    (void)touch_path;
    (void)touch_swap;
    (void)touch_flip_x;
    (void)touch_flip_y;

    memset(dev, 0, sizeof(*dev));
    dev->key_fd = -1;
    dev->touch_fd = -1;
    dev->touch_ok = enable_touch ? 1 : 0;
    snprintf(dev->touch_name, sizeof(dev->touch_name), "%s",
             enable_touch ? "sim-touch" : "disabled");

    stdin_setup();
    LOGI("input(sim): 1/2/3=tabs space=click k=KEY0 l=light w=wave s=shake z/x/c=sysbtns");
    return 0;
}

void input_dev_close(input_dev_t *dev)
{
    stdin_restore();
    dev->touch_ok = 0;
}

int input_dev_wait(input_dev_t *dev, indev_event_t *ev, int timeout_ms)
{
    unsigned char buf[8];
    ssize_t n;
    int i;

    if (sim_pop(dev, ev)) return 1;

    n = read(STDIN_FILENO, buf, sizeof(buf));
    if (n > 0) {
        for (i = 0; i < (int)n; i++) {
            char c = (char)buf[i];
            if (c >= '1' && c <= '3') {
                int tab = c - '1';
                if (dev->touch_ok) {
                    int x = UI_TAB_X(tab) + UI_TAB_W / 2;
                    int y = UI_TAB_Y + UI_TAB_H / 2;
                    sim_push(dev, INDEV_EV_TOUCH_DOWN, x, y);
                    sim_push(dev, INDEV_EV_TOUCH_UP, x, y);
                }
            } else if (c == 'k' || c == 'K') {
                sim_push(dev, INDEV_EV_KEY0, 0, 0);
            } else if (c == ' ') {
                if (dev->touch_ok) {
                    int x = APP_SCREEN_W / 2;
                    int y = 330;
                    sim_push(dev, INDEV_EV_TOUCH_DOWN, x, y);
                    sim_push(dev, INDEV_EV_TOUCH_UP, x, y);
                }
            } else if (c == 'l' || c == 'L') {
                sim_ap3216c_cycle_light();
            } else if (c == 'w' || c == 'W') {
                sim_ap3216c_trigger_wave();
            } else if (c == 's' || c == 'S') {
                sim_icm20608_trigger_shake();
            } else if (c == 'z' || c == 'x' || c == 'c') {
                if (dev->touch_ok) {
                    int idx = (c == 'z') ? 0 : ((c == 'x') ? 1 : 2);
                    int px = SYS_BTN_X(idx) + SYS_BTN_W / 2;
                    int py = SYS_BTN_Y + SYS_BTN_H / 2;
                    sim_push(dev, INDEV_EV_TOUCH_DOWN, px, py);
                    sim_push(dev, INDEV_EV_TOUCH_UP, px, py);
                }
            }
        }
        if (sim_pop(dev, ev)) return 1;
    }

    if (timeout_ms > 0) {
        usleep((useconds_t)timeout_ms * 1000);
    }
    return 0;
}

int input_dev_has_key(const input_dev_t *dev)
{
    (void)dev;
    return 1;
}

int input_dev_has_touch(const input_dev_t *dev)
{
    return dev->touch_ok ? 1 : 0;
}

const char *input_dev_touch_name(const input_dev_t *dev)
{
    return dev->touch_name;
}
