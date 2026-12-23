#include "app.h"

#include <stdio.h>
#include <string.h>
#include <time.h>
#include <errno.h>

#include "core/feedback.h"
#include "threads/sensor_thread.h"
#include "threads/input_thread.h"
#include "threads/http_thread.h"
#include "ui/ui.h"

volatile sig_atomic_t g_stop = 0;

/* 关键线程：启动失败则整体退出；其他线程失败只降级（dev_ok[]=0） */
static const int THREAD_CRITICAL[TID_COUNT] = {
    [TID_SENSOR]   = 1,
    [TID_INPUT]    = 0,
    [TID_UI]       = 1,
    [TID_FEEDBACK] = 0,
    [TID_HTTP]     = 0,
};

int64_t app_now_ms(void)
{
    struct timespec ts;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (int64_t)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;
}

void app_config_defaults(app_config_t *cfg)
{
    memset(cfg, 0, sizeof(*cfg));
    cfg->fps          = DEFAULT_FPS;
    cfg->http_port    = DEFAULT_HTTP_PORT;
    cfg->log_level    = LOG_LEVEL_INFO;
    cfg->als_night_th    = 40;
    cfg->als_day_th      = 80;
    cfg->ps_delta        = 60;
    cfg->init_theme_mode = THEME_MODE_NIGHT;
    cfg->wave_enable     = 0;
    cfg->touch_enable    = 1;
    cfg->touch_dev[0] = '\0';
}

int app_init(app_t *app, const app_config_t *cfg)
{
    memset(app, 0, sizeof(*app));
    app->cfg      = *cfg;
    app->start_ms = app_now_ms();

    state_init(app);

    if (pthread_mutex_init(&app->ready_lock, NULL) != 0) return -1;
    if (pthread_cond_init(&app->ready_cond, NULL) != 0) return -1;

    return 0;
}

void app_thread_ready(app_t *app, thread_id_t id, int ok, const char *msg)
{
    if ((int)id < 0 || id >= TID_COUNT) return;

    pthread_mutex_lock(&app->ready_lock);
    app->thread_ok[id] = ok ? 1 : 0;
    snprintf(app->thread_msg[id], APP_THREAD_MSG_LEN, "%s", msg ? msg : "");
    app->ready_count++;
    pthread_cond_broadcast(&app->ready_cond);
    pthread_mutex_unlock(&app->ready_lock);

    if (ok) {
        LOGI("thread %-8s ready (%s)", thread_name(id), msg ? msg : "ok");
    } else {
        LOGE("thread %-8s FAILED (%s)", thread_name(id), msg ? msg : "error");
    }
}

int app_start(app_t *app)
{
    typedef struct {
        thread_id_t id;
        void *(*fn)(void *);
        const char *name;
    } entry_t;

    static const entry_t TABLE[] = {
        { TID_FEEDBACK, feedback_thread_main, "feedback" },
        { TID_SENSOR,   sensor_thread_main,   "sensor"   },
        { TID_INPUT,    input_thread_main,    "input"    },
        { TID_UI,       ui_thread_main,       "ui"       },
        { TID_HTTP,     http_thread_main,     "http"     },
    };
    size_t i;

    for (i = 0; i < sizeof(TABLE) / sizeof(TABLE[0]); i++) {
        const entry_t *e = &TABLE[i];
        int rc;

        if (e->id == TID_HTTP && app->cfg.http_port <= 0) {
            LOGI("thread %-8s disabled (--no-http)", e->name);
            continue;
        }

        pthread_mutex_lock(&app->ready_lock);
        app->started_count++;
        app->thread_attempted[e->id] = 1;
        pthread_mutex_unlock(&app->ready_lock);

        rc = pthread_create(&app->tids[e->id], NULL, e->fn, app);
        if (rc != 0) {
            LOGE("pthread_create %s failed: %s", e->name, strerror(rc));
            app->thread_started[e->id] = 0;
            app_thread_ready(app, e->id, 0, "create failed");
            continue;
        }

        app->thread_started[e->id] = 1;
        LOGD("thread %s created", e->name);
    }

    return 0;
}

int app_wait_ready(app_t *app, int timeout_ms)
{
    struct timespec deadline;
    int got_all;
    int started;
    int crit_fail = 0;
    int i;

    clock_gettime(CLOCK_REALTIME, &deadline);
    deadline.tv_sec  += timeout_ms / 1000;
    deadline.tv_nsec += (long)(timeout_ms % 1000) * 1000000L;
    if (deadline.tv_nsec >= 1000000000L) {
        deadline.tv_sec++;
        deadline.tv_nsec -= 1000000000L;
    }

    pthread_mutex_lock(&app->ready_lock);

    while (app->ready_count < app->started_count) {
        if (pthread_cond_timedwait(&app->ready_cond, &app->ready_lock, &deadline) == ETIMEDOUT) {
            break;
        }
    }
    got_all = (app->ready_count >= app->started_count);
    started = app->started_count;

    for (i = 0; i < TID_COUNT; i++) {
        if (!app->thread_attempted[i]) continue;
        if (!app->thread_ok[i] && THREAD_CRITICAL[i]) {
            LOGE("critical thread %s failed: %s",
                 thread_name((thread_id_t)i), app->thread_msg[i]);
            crit_fail = 1;
        }
    }

    pthread_mutex_unlock(&app->ready_lock);

    if (!got_all) {
        LOGE("startup handshake timeout after %d ms (%d/%d reported)",
             timeout_ms, app->ready_count, app->started_count);
        return -1;
    }
    if (crit_fail) return -1;

    LOGI("all %d threads ready", started);
    return 0;
}

void app_request_stop(app_t *app)
{
    app->stop_requested = 1;
    state_notify_stop(app);
    feedback_request_stop();
}

void app_join(app_t *app)
{
    static const thread_id_t ORDER[] = {
        TID_HTTP, TID_UI, TID_INPUT, TID_SENSOR, TID_FEEDBACK
    };
    size_t i;

    for (i = 0; i < sizeof(ORDER) / sizeof(ORDER[0]); i++) {
        thread_id_t id = ORDER[i];
        if (!app->thread_started[id]) continue;
        pthread_join(app->tids[id], NULL);
        LOGD("thread %s joined", thread_name(id));
    }
}

void app_destroy(app_t *app)
{
    state_destroy(app);
    pthread_cond_destroy(&app->ready_cond);
    pthread_mutex_destroy(&app->ready_lock);
}

int app_is_stopping(const app_t *app)
{
    return g_stop || app->stop_requested;
}
