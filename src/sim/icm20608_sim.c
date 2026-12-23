#include "hal/icm20608.h"
#include "sim/sim_ctrl.h"
#include "common/log.h"

#include <math.h>
#include <string.h>
#include <stdint.h>
#include <time.h>

/*
 * PC 仿真后端（只编进 make host 版本）：
 * 用两个不同频率的正弦合成缓慢摇晃的虚拟姿态，输出与真实驱动相同的 7 个原始整数；
 * 键盘 s 可触发一次约 250ms 的晃动尖峰（加速度模值明显偏离 1g），用于验证晃动报警。
 */

static int64_t g_shake_until_ms;

static int64_t sim_now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
}

static double sim_now_s(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (double)ts.tv_sec + (double)ts.tv_nsec / 1000000000.0;
}

void sim_icm20608_trigger_shake(void)
{
    g_shake_until_ms = sim_now_ms() + 250;
    LOGI("icm20608(sim): shake pulse");
}

int icm20608_open(icm20608_t *dev)
{
    memset(dev, 0, sizeof(*dev));
    dev->fd = -1;
    g_shake_until_ms = 0;
    LOGI("icm20608(sim): synthetic tilt data enabled; key: s=shake");
    return 0;
}

void icm20608_close(icm20608_t *dev)
{
    (void)dev;
}

int icm20608_read_raw(icm20608_t *dev, int raw[7])
{
    double t = sim_now_s();
    double ax = 0.32 * sin(t * 0.9);            /* ±0.32 g：左右 */
    double ay = 0.24 * sin(t * 0.55 + 1.0);     /* ±0.24 g：前后 */
    double az;
    double rem;
    double temp = 27.5 + 0.4 * sin(t * 0.07);

    (void)dev;

    if (sim_now_ms() < g_shake_until_ms) {
        ax += 1.80;
        ay += 1.20;
    }

    rem = 1.0 - ax * ax - ay * ay;
    az = (rem > 0.0) ? sqrt(rem) : 0.0;

    raw[0] = (int)( 22.0 * cos(t * 0.9) * 16.4);           /* gx: deg/s * 16.4 */
    raw[1] = (int)( 13.0 * cos(t * 0.55 + 1.0) * 16.4);    /* gy */
    raw[2] = 0;                                            /* gz */
    raw[3] = (int)(ax * 2048.0);
    raw[4] = (int)(ay * 2048.0);
    raw[5] = (int)(az * 2048.0);
    raw[6] = (int)((temp - 25.0) * 326.8 + 25.0);
    return 0;
}
