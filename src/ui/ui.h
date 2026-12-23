#ifndef POSTURE_UI_H
#define POSTURE_UI_H

#include "core/types.h"

struct app;

/* UI 线程入口：阶段 2 起独占 /dev/fb0，30fps 渲染 + 消费事件队列 */
void *ui_thread_main(void *arg);

/*
 * 命令统一入口：触摸按钮 / KEY0 / 网页控制命令（EV_WEB_CMD）最终都走这里，
 * 保证屏幕与网页行为一致。只在 UI 线程调用。
 */
void ui_apply_command(struct app *app, ui_cmd_t cmd, int arg);

#endif /* POSTURE_UI_H */
