#include "hal/gpio_dev.h"
#include "common/log.h"

#include <stdint.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>

/* 真实蜂鸣器 / LED 后端（只编进 ARM 版） */

int gpio_dev_open(gpio_dev_t *dev)
{
    memset(dev, 0, sizeof(*dev));
    dev->beep_fd = -1;
    dev->led_fd = -1;

    dev->beep_fd = open("/dev/beep", O_RDWR | O_CLOEXEC);
    if (dev->beep_fd < 0) {
        LOGW("gpio: open /dev/beep failed: %s", strerror(errno));
    }
    dev->led_fd = open("/dev/gpioled", O_RDWR | O_CLOEXEC);
    if (dev->led_fd < 0) {
        LOGW("gpio: open /dev/gpioled failed: %s", strerror(errno));
    }

    if (dev->beep_fd < 0 && dev->led_fd < 0) return -1;
    return 0;
}

void gpio_dev_close(gpio_dev_t *dev)
{
    if (dev->beep_fd >= 0) {
        close(dev->beep_fd);
        dev->beep_fd = -1;
    }
    if (dev->led_fd >= 0) {
        close(dev->led_fd);
        dev->led_fd = -1;
    }
}

static int write_on(int fd, int on)
{
    uint8_t v = on ? 1 : 0;

    if (fd < 0) return -1;
    if (write(fd, &v, 1) != 1) return -1;
    return 0;
}

int gpio_dev_set_beep(gpio_dev_t *dev, int on)
{
    return write_on(dev->beep_fd, on);
}

int gpio_dev_set_led(gpio_dev_t *dev, int on)
{
    return write_on(dev->led_fd, on);
}

int gpio_dev_has_beep(const gpio_dev_t *dev)
{
    return dev->beep_fd >= 0;
}

int gpio_dev_has_led(const gpio_dev_t *dev)
{
    return dev->led_fd >= 0;
}
