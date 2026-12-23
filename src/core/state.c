#include "core/state.h"
#include "app.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <math.h>

/*
 * 共享状态实现
 *
 * 并发约定：
 *  1. 所有对 app->snap / evq / calib_requested 的访问都必须在 app->lock 内。
 *  2. 锁内只做内存拷贝，不调用可能阻塞的函数（无 I/O、无绘制、无 sleep）。
 *  3. state_snapshot() 返回的是一份值拷贝，调用者拿在手里随便用。
 */

static void make_deadline(struct timespec *ts, int timeout_ms)
{
    clock_gettime(CLOCK_REALTIME, ts);
    ts->tv_sec  += timeout_ms / 1000;
    ts->tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (ts->tv_nsec >= 1000000000L) {
        ts->tv_sec++;
        ts->tv_nsec -= 1000000000L;
    }
}

void state_init(struct app *app)
{
    pthread_mutex_init(&app->lock, NULL);
    pthread_cond_init(&app->ev_cond, NULL);

    memset(&app->snap, 0, sizeof(app->snap));
    app->snap.page       = PAGE_MONITOR;
    app->snap.theme_mode = app->cfg.init_theme_mode;
    app->snap.theme      = (app->cfg.init_theme_mode == THEME_MODE_DAY) ? THEME_DAY : THEME_NIGHT;
    app->snap.game.state = GAME_IDLE;
    snprintf(app->snap.game.level_name, sizeof(app->snap.game.level_name), "%s", "热身");

    app->evq_head        = 0;
    app->evq_count       = 0;
    app->calib_requested = 0;
}

void state_destroy(struct app *app)
{
    pthread_cond_destroy(&app->ev_cond);
    pthread_mutex_destroy(&app->lock);
}

void state_notify_stop(struct app *app)
{
    pthread_mutex_lock(&app->lock);
    pthread_cond_broadcast(&app->ev_cond);
    pthread_mutex_unlock(&app->lock);
}

void state_snapshot(struct app *app, app_snapshot_t *out)
{
    pthread_mutex_lock(&app->lock);
    memcpy(out, &app->snap, sizeof(*out));
    pthread_mutex_unlock(&app->lock);

    /* 运行时间在拷贝时实时计算，不需要任何线程去写它 */
    out->uptime_ms = app_now_ms() - app->start_ms;
}

/* ---------------- 写入方接口 ---------------- */

static int16_t clamp_mg(float g)
{
    long v = lrintf(g * 1000.0f);
    if (v > 32767)  v = 32767;
    if (v < -32768) v = -32768;
    return (int16_t)v;
}

void state_update_imu(struct app *app, const imu_sample_t *s)
{
    hist_sample_t hs;

    hs.x_mg = clamp_mg(s->ax);
    hs.y_mg = clamp_mg(s->ay);
    hs.z_mg = clamp_mg(s->az);

    pthread_mutex_lock(&app->lock);
    app->snap.imu = *s;

    app->snap.hist[app->snap.hist_head] = hs;
    app->snap.hist_head = (app->snap.hist_head + 1) % IMU_HIST_LEN;
    if (app->snap.hist_count < IMU_HIST_LEN) {
        app->snap.hist_count++;
    }
    pthread_mutex_unlock(&app->lock);
}

void state_update_light(struct app *app, const light_sample_t *s)
{
    pthread_mutex_lock(&app->lock);
    app->snap.light = *s;
    pthread_mutex_unlock(&app->lock);
}

void state_update_game(struct app *app, const game_status_t *g)
{
    pthread_mutex_lock(&app->lock);
    app->snap.game = *g;
    pthread_mutex_unlock(&app->lock);
}

void state_set_view(struct app *app, page_id_t page, theme_mode_t mode, theme_t resolved)
{
    pthread_mutex_lock(&app->lock);
    app->snap.page       = page;
    app->snap.theme_mode = mode;
    app->snap.theme      = resolved;
    pthread_mutex_unlock(&app->lock);
}

void state_get_view(struct app *app, page_id_t *page, theme_mode_t *mode, theme_t *resolved)
{
    pthread_mutex_lock(&app->lock);
    if (page)     *page     = app->snap.page;
    if (mode)     *mode     = app->snap.theme_mode;
    if (resolved) *resolved = app->snap.theme;
    pthread_mutex_unlock(&app->lock);
}

void state_set_theme_mode(struct app *app, theme_mode_t mode)
{
    pthread_mutex_lock(&app->lock);
    app->snap.theme_mode = mode;
    pthread_mutex_unlock(&app->lock);
}

void state_set_device(struct app *app, dev_id_t dev, int ok)
{
    if ((int)dev < 0 || dev >= DEV_COUNT) return;
    pthread_mutex_lock(&app->lock);
    app->snap.dev_ok[dev] = ok ? 1 : 0;
    pthread_mutex_unlock(&app->lock);
}

void state_set_touch_name(struct app *app, const char *name)
{
    pthread_mutex_lock(&app->lock);
    snprintf(app->snap.touch_name, sizeof(app->snap.touch_name), "%s", name ? name : "");
    pthread_mutex_unlock(&app->lock);
}

void state_set_fps(struct app *app, uint32_t fps)
{
    pthread_mutex_lock(&app->lock);
    app->snap.fps = fps;
    pthread_mutex_unlock(&app->lock);
}

void state_inc_alerts(struct app *app)
{
    pthread_mutex_lock(&app->lock);
    app->snap.alerts++;
    pthread_mutex_unlock(&app->lock);
}

void state_inc_http_requests(struct app *app)
{
    pthread_mutex_lock(&app->lock);
    app->snap.http_requests++;
    pthread_mutex_unlock(&app->lock);
}

/* ---------------- 事件队列 ---------------- */

int state_post_event(struct app *app, const app_event_t *ev)
{
    int tail;

    pthread_mutex_lock(&app->lock);

    if (app->stop_requested || g_stop) {
        pthread_mutex_unlock(&app->lock);
        return -1;
    }

    if (app->evq_count >= EVENT_QUEUE_CAP) {
        /* 队列满：丢最旧，保留最新动作（触摸/挥手不能因旧事件卡住） */
        app->evq_head = (app->evq_head + 1) % EVENT_QUEUE_CAP;
        app->evq_count--;
        app->snap.ev_overflow++;
    }

    tail = (app->evq_head + app->evq_count) % EVENT_QUEUE_CAP;
    app->evq[tail] = *ev;
    app->evq_count++;
    app->snap.events_total++;

    pthread_cond_signal(&app->ev_cond);
    pthread_mutex_unlock(&app->lock);
    return 0;
}

int state_wait_event(struct app *app, app_event_t *out, int timeout_ms)
{
    struct timespec deadline;

    if (timeout_ms < 0) timeout_ms = 0;
    make_deadline(&deadline, timeout_ms);

    pthread_mutex_lock(&app->lock);

    while (app->evq_count == 0 && !app->stop_requested && !g_stop) {
        if (timeout_ms == 0) break;
        if (pthread_cond_timedwait(&app->ev_cond, &app->lock, &deadline) == ETIMEDOUT) {
            break;
        }
    }

    if (app->evq_count > 0 && !app->stop_requested && !g_stop) {
        *out = app->evq[app->evq_head];
        app->evq_head = (app->evq_head + 1) % EVENT_QUEUE_CAP;
        app->evq_count--;
        pthread_mutex_unlock(&app->lock);
        return 0;
    }

    pthread_mutex_unlock(&app->lock);
    return -1;
}

/* ---------------- 校准请求 ---------------- */

void state_request_calib(struct app *app)
{
    pthread_mutex_lock(&app->lock);
    app->calib_requested = 1;
    pthread_mutex_unlock(&app->lock);
}

int state_take_calib_request(struct app *app)
{
    int v;

    pthread_mutex_lock(&app->lock);
    v = app->calib_requested;
    app->calib_requested = 0;
    pthread_mutex_unlock(&app->lock);
    return v;
}
