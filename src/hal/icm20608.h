#ifndef POSTURE_ICM20608_H
#define POSTURE_ICM20608_H

/*
 * ICM20608 硬件抽象
 * 读取约定（沿用已实测驱动）：read(fd, buf, 28) 返回 0 表示成功，
 * raw[0..2]=陀螺仪，raw[3..5]=加速度，raw[6]=温度原始值。
 */
typedef struct {
    int fd;
} icm20608_t;

int  icm20608_open(icm20608_t *dev);              /* 0 成功，-1 失败 */
void icm20608_close(icm20608_t *dev);
int  icm20608_read_raw(icm20608_t *dev, int raw[7]); /* 0 成功，-1 失败 */

#endif /* POSTURE_ICM20608_H */
