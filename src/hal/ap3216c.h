#ifndef POSTURE_AP3216C_H
#define POSTURE_AP3216C_H

#include <stdint.h>

/*
 * AP3216C（I2C 光感 + 接近 + 红外）硬件抽象
 *
 * 读取约定（沿用 21_iic 例程驱动）：read(fd, buf, 6) 返回 0 表示成功，
 * buf 是 3 个 int16（驱动内部是 short data[3]）：ir、als、ps 原始计数。
 * ARM 版读 /dev/ap3216c；host 仿真版由键盘 l/w 控制光照档位与挥手脉冲。
 */
typedef struct {
    int fd;
} ap3216c_t;

int  ap3216c_open(ap3216c_t *dev);          /* 0 成功，-1 失败 */
void ap3216c_close(ap3216c_t *dev);
int  ap3216c_read_raw(ap3216c_t *dev, uint16_t *ir, uint16_t *als, uint16_t *ps); /* 0 成功 */

#endif /* POSTURE_AP3216C_H */
