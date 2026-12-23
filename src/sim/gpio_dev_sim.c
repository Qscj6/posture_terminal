#include "hal/gpio_dev.h"
#include "common/log.h"

#include <string.h>

/*
 * PC 仿真后端（只编进 make host 版本）：
 * 不访问任何设备，只在 BEEP/LED 状态变化时打印一行日志，
 * 用来在无开发板时验证反馈模式的时序（如 30ms LED 闪烁、80/50/80ms 蜂鸣器节奏）。
 */

static int g_beep = 0;
static int g_led = 0;

int gpio_dev_open(gpio_dev_t *dev)
{
    memset(dev, 0, sizeof(*dev));
    dev->beep_fd = -1;
    dev->led_fd = -1;
    g_beep = 0;
    g_led = 0;
    LOGI("gpio(sim): beep/led state changes will be printed");
    return 0;
}

void gpio_dev_close(gpio_dev_t *dev)
{
    (void)dev;
}

int gpio_dev_set_beep(gpio_dev_t *dev, int on)
{
    int v = on ? 1 : 0;

    (void)dev;
    if (v != g_beep) {
        g_beep = v;
        LOGI("gpio(sim): beep=%d led=%d", g_beep, g_led);
    }
    return 0;
}

int gpio_dev_set_led(gpio_dev_t *dev, int on)
{
    int v = on ? 1 : 0;

    (void)dev;
    if (v != g_led) {
        g_led = v;
        LOGI("gpio(sim): beep=%d led=%d", g_beep, g_led);
    }
    return 0;
}

int gpio_dev_has_beep(const gpio_dev_t *dev)
{
    (void)dev;
    return 1;
}

int gpio_dev_has_led(const gpio_dev_t *dev)
{
    (void)dev;
    return 1;
}
