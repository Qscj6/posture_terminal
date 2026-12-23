#ifndef POSTURE_APP_H
#define POSTURE_APP_H

#include <signal.h>
#include <pthread.h>
#include <stdint.h>

#include "core/types.h"
#include "core/state.h"
#include "common/log.h"

#define APP_THREAD_MSG_LEN 64

/*
 * app_t：整个程序唯一的应用上下文
 *
 * 锁的归属：
 *   lock       —— state 模块的共享数据（snap / evq / calib_requested），由 state.c 加锁
 *   ready_lock —— 线程启动握手字段（started_count / ready_count / thread_ok ...）
 * 其他字段（cfg / start_ms / tids / stop_requested）在初始化后只读或被单线程访问。
 */
typedef struct app {
    app_config_t cfg;
    int64_t      start_ms;

    /* ---- state 模块数据：受 lock 保护 ---- */
    pthread_mutex_t lock;
    pthread_cond_t  ev_cond;
    app_snapshot_t  snap;
    app_event_t     evq[EVENT_QUEUE_CAP];
    int             evq_head;
    int             evq_count;
    int             calib_requested;

    /* ---- 停止标志：1 = 请求退出 ---- */
    volatile int    stop_requested;

    /* ---- 线程就绪握手：受 ready_lock 保护 ---- */
    pthread_mutex_t ready_lock;
    pthread_cond_t  ready_cond;
    int             started_count;                  /* 计划启动的线程数 */
    int             ready_count;                    /* 已调用 app_thread_ready 的线程数 */
    int             thread_started[TID_COUNT];      /* pthread_create 成功（join 用） */
    int             thread_attempted[TID_COUNT];    /* 尝试启动过（关键线程判定用） */
    int             thread_ok[TID_COUNT];
    char            thread_msg[TID_COUNT][APP_THREAD_MSG_LEN];

    pthread_t       tids[TID_COUNT];
} app_t;

/* 信号处理函数中置 1；主循环与各线程通过 app_is_stopping() / state_*() 读取 */
extern volatile sig_atomic_t g_stop;

void    app_config_defaults(app_config_t *cfg);
int     app_init(app_t *app, const app_config_t *cfg);

/* 依次创建 5 个工作线程；pthread_create 失败不会中断其余线程的创建 */
int     app_start(app_t *app);

/* 等待所有已计划线程报到（超时 timeout_ms）；关键线程失败返回 -1 */
int     app_wait_ready(app_t *app, int timeout_ms);

void    app_request_stop(app_t *app);
void    app_join(app_t *app);
void    app_destroy(app_t *app);
int     app_is_stopping(const app_t *app);

/* 每个线程在完成设备打开/初始化后调用一次 */
void    app_thread_ready(app_t *app, thread_id_t id, int ok, const char *msg);

/* 单调时钟毫秒（CLOCK_MONOTONIC），全程序统一时间基准 */
int64_t app_now_ms(void);

#endif /* POSTURE_APP_H */
