#include "hal/ap3216c.h"
#include "sim/sim_ctrl.h"
#include "common/log.h"

#include <string.h>
#include <time.h>

/*
 * PC 仿真后端（只编进 make host 版本）：
 *   光照档位（4 档，键盘 l 循环）：
 *     0 normal ALS=55  （位于 40/80 迟滞区间中间，保持当前主题）
 *     1 bright ALS=120 （>80，自动切日间主题）
 *     2 mid    ALS=70  （仍在迟滞区间中间：从日间过来时应保持日间，验证迟滞）
 *     3 dark   ALS=15  （<40，自动切夜间主题）
 *   接近 PS：基线 5，键盘 w 触发一次 250ms 的 500 脉冲，模拟挥手
 */

static const uint16_t ALS_LEVELS[4] = { 55, 120, 70, 15 };
static const char *const ALS_NAMES[4] = { "normal", "bright", "mid", "dark" };
static int g_als_idx;
static int64_t g_ps_pulse_until_ms;

static int64_t sim_now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
}

int ap3216c_open(ap3216c_t *dev)
{
    memset(dev, 0, sizeof(*dev));
    dev->fd = -1;
    g_als_idx = 0;
    g_ps_pulse_until_ms = 0;
    LOGI("ap3216c(sim): light normal (ALS=55); keys: l=cycle light, w=wave");
    return 0;
}

void ap3216c_close(ap3216c_t *dev)
{
    (void)dev;
}

void sim_ap3216c_cycle_light(void)
{
    g_als_idx = (g_als_idx + 1) % 4;
    LOGI("ap3216c(sim): light -> %s (ALS=%u)",
         ALS_NAMES[g_als_idx], (unsigned)ALS_LEVELS[g_als_idx]);
}

void sim_ap3216c_trigger_wave(void)
{
    g_ps_pulse_until_ms = sim_now_ms() + 250;
    LOGI("ap3216c(sim): PS pulse (wave)");
}

int ap3216c_read_raw(ap3216c_t *dev, uint16_t *ir, uint16_t *als, uint16_t *ps)
{
    uint16_t a = ALS_LEVELS[g_als_idx];

    (void)dev;

    *als = a;
    *ir  = (uint16_t)(a / 2 + 3);
    *ps  = (sim_now_ms() < g_ps_pulse_until_ms) ? 500 : 5;
    return 0;
}
