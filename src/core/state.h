#ifndef POSTURE_STATE_H
#define POSTURE_STATE_H

#include "core/types.h"

struct app;

/* 初始化 / 销毁 state 模块（锁、条件变量、默认快照） */
void state_init(struct app *app);
void state_destroy(struct app *app);

/* 广播 ev_cond，让 state_wait_event 立即醒来（停止时用） */
void state_notify_stop(struct app *app);

/* 快照：加锁整体值拷贝（UI 每帧 / HTTP 每次请求调用） */
void state_snapshot(struct app *app, app_snapshot_t *out);

/* 写入方接口（全部在锁内做内存拷贝，绝不做 I/O） */
void state_update_imu(struct app *app, const imu_sample_t *s);     /* 同时推入波形环 */
void state_update_light(struct app *app, const light_sample_t *s);
void state_update_game(struct app *app, const game_status_t *g);
void state_set_view(struct app *app, page_id_t page, theme_mode_t mode, theme_t resolved);
void state_get_view(struct app *app, page_id_t *page, theme_mode_t *mode, theme_t *resolved);
void state_set_theme_mode(struct app *app, theme_mode_t mode);
void state_set_device(struct app *app, dev_id_t dev, int ok);
void state_set_touch_name(struct app *app, const char *name);
void state_set_fps(struct app *app, uint32_t fps);
void state_inc_alerts(struct app *app);
void state_inc_http_requests(struct app *app);

/*
 * 事件队列（环形，容量 EVENT_QUEUE_CAP）
 * - 生产者：input / sensor / http 线程，非阻塞；队列满时丢最旧并 ev_overflow++
 * - 消费者：只有 ui 线程
 * - state_post_event: 0 成功；-1 表示已请求停止
 * - state_wait_event: 0 取到事件；-1 超时或已停止（返回时可能未写 out）
 */
int  state_post_event(struct app *app, const app_event_t *ev);
int  state_wait_event(struct app *app, app_event_t *out, int timeout_ms);

/* 校准请求标志：ui 置位，sensor 线程取走并清零 */
void state_request_calib(struct app *app);
int  state_take_calib_request(struct app *app);

#endif /* POSTURE_STATE_H */
