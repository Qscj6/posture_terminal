#ifndef POSTURE_INPUT_DEV_H
#define POSTURE_INPUT_DEV_H

#include <stdint.h>

/*
 * 输入硬件抽象：KEY0 + 电容触摸
 *
 * 真实实现（src/hal/input_dev.c，ARM 版）：
 *   - /dev/imx6uirq：非阻塞 read 返回 0 且 k==1 视为一次按键
 *   - 触摸：自动探测 /dev/input/event*（EVIOCGNAME 匹配 ft5/gt9/goodix/edt 等），
 *           解析多点触摸协议 B（ABS_MT_SLOT / ABS_MT_TRACKING_ID / ABS_MT_POSITION_X/Y + SYN_REPORT），
 *           按 EVIOCGABS 取到的范围线性映射到 1024x600 屏幕坐标
 * 仿真实现（src/sim/input_dev_sim.c，host 版）：
 *   - 终端键盘：1/2/3 = 点击顶栏三个页签，k = KEY0
 */

typedef enum {
    INDEV_EV_NONE = 0,
    INDEV_EV_KEY0,
    INDEV_EV_TOUCH_DOWN,
    INDEV_EV_TOUCH_MOVE,
    INDEV_EV_TOUCH_UP
} indev_ev_type_t;

typedef struct {
    indev_ev_type_t type;
    int x, y;               /* TOUCH_*：已映射到屏幕坐标 */
} indev_event_t;

#define INDEV_MAX_SLOTS     10
#define INDEV_PENDING_MAX   8

typedef struct {
    int  key_fd;
    int  touch_fd;
    int  touch_ok;
    int  touch_swap, touch_flip_x, touch_flip_y;
    char touch_name[32];

    /* 触摸坐标范围（EVIOCGABS） */
    int  abs_x_min, abs_x_max;
    int  abs_y_min, abs_y_max;

    /* MT 协议 B 解析状态 */
    int      cur_slot;
    uint8_t  slot_active[INDEV_MAX_SLOTS];
    int      slot_raw_x[INDEV_MAX_SLOTS];
    int      slot_raw_y[INDEV_MAX_SLOTS];
    uint8_t  emitted_active;
    int      emitted_x, emitted_y;      /* 最近一次上报的屏幕坐标 */

    /* 一次读到多帧时缓存的高层事件 */
    indev_event_t pending[INDEV_PENDING_MAX];
    int  pend_head, pend_count;
} input_dev_t;

int  input_dev_open(input_dev_t *dev,
                    int enable_touch, const char *touch_path,
                    int touch_swap, int touch_flip_x, int touch_flip_y);
void input_dev_close(input_dev_t *dev);

/*
 * 等待下一个高层事件，最多 timeout_ms：
 *   1 = 取到事件；0 = 超时；-1 = 设备失效
 */
int  input_dev_wait(input_dev_t *dev, indev_event_t *ev, int timeout_ms);

int  input_dev_has_key(const input_dev_t *dev);
int  input_dev_has_touch(const input_dev_t *dev);
const char *input_dev_touch_name(const input_dev_t *dev);

#endif /* POSTURE_INPUT_DEV_H */
