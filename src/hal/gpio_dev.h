#ifndef POSTURE_GPIO_DEV_H
#define POSTURE_GPIO_DEV_H

/*
 * 蜂鸣器 / LED 硬件抽象
 * 约定：write(fd, &val, 1)，1 开、0 关（沿用已实测驱动）
 * ARM 版：/dev/beep、/dev/gpioled；host 仿真版：打印状态变化
 */
typedef struct {
    int beep_fd;
    int led_fd;
} gpio_dev_t;

int  gpio_dev_open(gpio_dev_t *dev);      /* 0 至少打开一个；-1 两个都不可用 */
void gpio_dev_close(gpio_dev_t *dev);
int  gpio_dev_set_beep(gpio_dev_t *dev, int on);   /* 0 成功，-1 不可用/写失败 */
int  gpio_dev_set_led(gpio_dev_t *dev, int on);    /* 0 成功，-1 不可用/写失败 */
int  gpio_dev_has_beep(const gpio_dev_t *dev);
int  gpio_dev_has_led(const gpio_dev_t *dev);

#endif /* POSTURE_GPIO_DEV_H */
