#ifndef POSTURE_FEEDBACK_H
#define POSTURE_FEEDBACK_H

#include "core/types.h"

struct app;

/*
 * 反馈线程（core/feedback.c）：
 *   - 独占 /dev/beep、/dev/gpioled（通过 hal/gpio_dev），按模式表做非阻塞时序
 *   - 其他线程只调用 feedback_post() 投递模式，不直接碰设备，也不阻塞
 *   - 同一模式已在排队时忽略；队列（容量 8）满时丢弃新请求
 */
void *feedback_thread_main(void *arg);
void  feedback_post(struct app *app, fb_pattern_t pat);
void  feedback_request_stop(void);   /* app_request_stop() 调用，立即唤醒反馈线程 */

#endif /* POSTURE_FEEDBACK_H */
