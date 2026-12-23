#include "core/feedback.h"
#include "app.h"
#include "hal/gpio_dev.h"

#include <string.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>

/*
 * 反馈模式引擎
 *
 * 每个模式是一张步骤表：{ 持续时间ms, beep 电平, led 电平 }。
 * 反馈线程取出一个模式后逐步执行：先写电平，再睡该步时长；
 * 所有睡眠都按 app_now_ms() 截止时间分段等待，停止请求最多 20ms 内响应。
 * 模式执行完或被打断后都会把 beep/led 拉回 0。
 */

#define FB_QUEUE_CAP 8
#define ARR_LEN(a)   ((int)(sizeof(a) / sizeof((a)[0])))

typedef struct {
    uint16_t ms;
    uint8_t  beep;
    uint8_t  led;
} fb_step_t;

typedef struct {
    const fb_step_t *steps;
    int count;
} fb_pattern_def_t;

static const fb_step_t ST_CLICK[]     = { {30,0,1}, {40,0,0} };
static const fb_step_t ST_WALL[]      = { {25,1,0} };
static const fb_step_t ST_STAR[]      = { {40,1,1} };
static const fb_step_t ST_HOLE[]      = { {120,1,1}, {200,0,1} };
static const fb_step_t ST_TRAP[]      = { {80,1,1}, {50,0,1}, {80,1,1}, {150,0,1} };
static const fb_step_t ST_CLEAR[]     = { {60,1,1}, {60,0,0}, {60,1,1} };
static const fb_step_t ST_WIN[]       = { {70,1,1}, {70,0,0}, {70,1,1}, {70,0,0},
                                          {70,1,1}, {70,0,0}, {70,1,1}, {70,0,0} };
static const fb_step_t ST_ALERT[]     = { {70,1,0}, {70,0,0}, {70,1,0}, {70,0,0},
                                          {70,1,0}, {70,0,0} };
static const fb_step_t ST_BOOT[]      = { {60,1,1}, {50,0,0}, {60,1,1} };
static const fb_step_t ST_TEST_BEEP[] = { {150,1,0} };
static const fb_step_t ST_TEST_LED[]  = { {400,0,1} };

static const fb_pattern_def_t PATTERNS[FB_PATTERN_COUNT] = {
    [FB_NONE]      = { NULL, 0 },
    [FB_CLICK]     = { ST_CLICK,     ARR_LEN(ST_CLICK) },
    [FB_WALL]      = { ST_WALL,      ARR_LEN(ST_WALL) },
    [FB_STAR]      = { ST_STAR,      ARR_LEN(ST_STAR) },
    [FB_HOLE]      = { ST_HOLE,      ARR_LEN(ST_HOLE) },
    [FB_TRAP]      = { ST_TRAP,      ARR_LEN(ST_TRAP) },
    [FB_CLEAR]     = { ST_CLEAR,     ARR_LEN(ST_CLEAR) },
    [FB_WIN]       = { ST_WIN,       ARR_LEN(ST_WIN) },
    [FB_ALERT]     = { ST_ALERT,     ARR_LEN(ST_ALERT) },
    [FB_BOOT]      = { ST_BOOT,      ARR_LEN(ST_BOOT) },
    [FB_TEST_BEEP] = { ST_TEST_BEEP, ARR_LEN(ST_TEST_BEEP) },
    [FB_TEST_LED]  = { ST_TEST_LED,  ARR_LEN(ST_TEST_LED) },
};

typedef struct {
    pthread_mutex_t lock;
    pthread_cond_t  cond;
    fb_pattern_t    queue[FB_QUEUE_CAP];
    int             head;
    int             count;
    int             stop;
    gpio_dev_t      gpio;
} feedback_ctx_t;

static feedback_ctx_t g_fb = {
    .lock = PTHREAD_MUTEX_INITIALIZER,
    .cond = PTHREAD_COND_INITIALIZER,
};

void feedback_request_stop(void)
{
    pthread_mutex_lock(&g_fb.lock);
    g_fb.stop = 1;
    pthread_cond_broadcast(&g_fb.cond);
    pthread_mutex_unlock(&g_fb.lock);
}

void feedback_post(struct app *app, fb_pattern_t pat)
{
    int i;
    int tail;

    if ((int)pat <= (int)FB_NONE || (int)pat >= (int)FB_PATTERN_COUNT) return;

    pthread_mutex_lock(&g_fb.lock);

    if (g_fb.stop || (app && app_is_stopping(app))) {
        pthread_mutex_unlock(&g_fb.lock);
        return;
    }

    /* 同一模式已在排队：忽略，避免同一种提示音连续重复 */
    for (i = 0; i < g_fb.count; i++) {
        int idx = (g_fb.head + i) % FB_QUEUE_CAP;
        if (g_fb.queue[idx] == pat) {
            pthread_mutex_unlock(&g_fb.lock);
            return;
        }
    }

    /* 队列满：丢弃新请求，调用者永不阻塞 */
    if (g_fb.count >= FB_QUEUE_CAP) {
        pthread_mutex_unlock(&g_fb.lock);
        return;
    }

    tail = (g_fb.head + g_fb.count) % FB_QUEUE_CAP;
    g_fb.queue[tail] = pat;
    g_fb.count++;
    pthread_cond_signal(&g_fb.cond);
    pthread_mutex_unlock(&g_fb.lock);
}

void *feedback_thread_main(void *arg)
{
    app_t *app = (app_t *)arg;
    int got_gpio;

    pthread_setname_np(pthread_self(), "feedback");

    pthread_mutex_lock(&g_fb.lock);
    g_fb.head = 0;
    g_fb.count = 0;
    g_fb.stop = 0;
    pthread_mutex_unlock(&g_fb.lock);

    got_gpio = (gpio_dev_open(&g_fb.gpio) == 0);
    gpio_dev_set_beep(&g_fb.gpio, 0);
    gpio_dev_set_led(&g_fb.gpio, 0);

    state_set_device(app, DEV_BEEP, gpio_dev_has_beep(&g_fb.gpio));
    state_set_device(app, DEV_GPIOLED, gpio_dev_has_led(&g_fb.gpio));
    if (!got_gpio) {
        LOGW("feedback: beep/led not available, patterns run silently");
    }

    app_thread_ready(app, TID_FEEDBACK, 1, got_gpio ? "beep+led" : "silent");

    feedback_post(app, FB_BOOT);

    for (;;) {
        fb_pattern_t pat = FB_NONE;
        int have = 0;
        int stop_now;

        pthread_mutex_lock(&g_fb.lock);
        while (g_fb.count == 0 && !g_fb.stop) {
            struct timespec ts;
            clock_gettime(CLOCK_REALTIME, &ts);
            ts.tv_nsec += 100 * 1000000L;
            if (ts.tv_nsec >= 1000000000L) {
                ts.tv_sec++;
                ts.tv_nsec -= 1000000000L;
            }
            if (pthread_cond_timedwait(&g_fb.cond, &g_fb.lock, &ts) == ETIMEDOUT) {
                break;
            }
        }
        if (g_fb.count > 0) {
            pat = g_fb.queue[g_fb.head];
            g_fb.head = (g_fb.head + 1) % FB_QUEUE_CAP;
            g_fb.count--;
            have = 1;
        }
        stop_now = g_fb.stop;
        pthread_mutex_unlock(&g_fb.lock);

        if (!have) {
            if (stop_now || app_is_stopping(app)) break;
            continue;
        }

        {
            const fb_pattern_def_t *def = &PATTERNS[pat];
            int s;

            for (s = 0; s < def->count && !app_is_stopping(app); s++) {
                int64_t end;

                gpio_dev_set_beep(&g_fb.gpio, def->steps[s].beep);
                gpio_dev_set_led(&g_fb.gpio, def->steps[s].led);

                end = app_now_ms() + def->steps[s].ms;
                while (!app_is_stopping(app)) {
                    int64_t now = app_now_ms();
                    if (now >= end) break;
                    usleep((useconds_t)((end - now) * 1000));
                }
            }
        }

        /* 模式结束或被中断：输出拉回 0 */
        gpio_dev_set_beep(&g_fb.gpio, 0);
        gpio_dev_set_led(&g_fb.gpio, 0);
    }

    gpio_dev_set_beep(&g_fb.gpio, 0);
    gpio_dev_set_led(&g_fb.gpio, 0);
    gpio_dev_close(&g_fb.gpio);
    state_set_device(app, DEV_BEEP, 0);
    state_set_device(app, DEV_GPIOLED, 0);
    LOGI("feedback thread exit");
    return NULL;
}
