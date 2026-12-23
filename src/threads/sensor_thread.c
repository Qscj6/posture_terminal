#include "threads/sensor_thread.h"
#include "app.h"
#include "hal/icm20608.h"
#include "hal/ap3216c.h"

#include <math.h>
#include <string.h>
#include <unistd.h>

/*
 * 传感器线程（阶段 5）
 *
 *   ICM20608 50Hz：
 *     原始 7 整数 -> 换算 g/deg/s/℃ -> 减零点 + 轴映射 -> 姿态角/模值 -> 发布快照
 *     晃动检测：|mag - 1g| > 0.6g 连续 2 拍 -> EV_SHAKE_ALERT（冷却 2s）
 *
 *   AP3216C 10Hz（每 5 拍读一次）：
 *     ir/als/ps 发布快照（UI 据此做自动主题迟滞切换 + 光感卡片显示）
 *     挥手识别：PS 超过 基线+ps_delta 后，在 800ms 内回落到阈值以下 -> EV_GESTURE_WAVE
 *     （冷却 1.2s；手一直挡着超过 800ms 不算挥手）
 *
 *   事件只投递到事件队列，由 UI 线程统一处理；不在这里做任何 UI/反馈操作。
 */

#define IMU_PERIOD_MS     20
#define CALIB_SAMPLES     10
#define RAD2DEG           57.29578f

#define AP_TICKS          5        /* 5 * 20ms = 100ms，AP3216C 10Hz */
#define WAVE_MAX_MS       800
#define WAVE_COOLDOWN_MS  1200

#define SHAKE_DELTA_G     0.6f
#define SHAKE_SAMPLES     2
#define SHAKE_COOLDOWN_MS 2000

static void calibrate_zero(icm20608_t *icm, float *ax0, float *ay0)
{
    float sx = 0.0f, sy = 0.0f;
    int n = 0;
    int i;

    for (i = 0; i < CALIB_SAMPLES; i++) {
        int raw[7];
        if (icm20608_read_raw(icm, raw) == 0) {
            sx += (float)raw[3] / 2048.0f;
            sy += (float)raw[4] / 2048.0f;
            n++;
        }
        usleep(10 * 1000);
    }

    if (n > 0) {
        *ax0 = sx / (float)n;
        *ay0 = sy / (float)n;
    } else {
        *ax0 = 0.0f;
        *ay0 = 0.0f;
    }
}

static void post_event(app_t *app, event_type_t type)
{
    app_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.ts_ms = app_now_ms();
    state_post_event(app, &ev);
}

/* 读一次 AP3216C：发布光感快照 + PS 挥手识别 */
static void ap3216c_poll(app_t *app, ap3216c_t *ap, uint32_t *seq,
                         int *baseline, int *prox_state, int64_t *prox_t0,
                         int64_t *last_wave_ms)
{
    uint16_t ir, als, ps;
    light_sample_t ls;
    int64_t now;
    int th;

    if (ap3216c_read_raw(ap, &ir, &als, &ps) != 0) return;

    now = app_now_ms();

    memset(&ls, 0, sizeof(ls));
    ls.seq   = ++(*seq);
    ls.ts_ms = now;
    ls.ir    = ir;
    ls.als   = als;
    ls.ps    = ps;
    ls.valid = 1;
    state_update_light(app, &ls);

    if (!app->cfg.wave_enable) return;

    if (*baseline < 0) {
        *baseline = (int)ps;
        return;
    }

    th = *baseline + app->cfg.ps_delta;

    if (*prox_state == 0) {
        if ((int)ps > th) {
            *prox_state = 1;
            *prox_t0 = now;
        } else {
            /* 空闲时用 2% 步长慢慢跟踪环境基线，一次挥手不会把基线带跑 */
            *baseline += ((int)ps - *baseline) / 50;
        }
    } else if (*prox_state == 1) {
        if ((int)ps <= th) {
            int64_t dur = now - *prox_t0;
            *prox_state = 0;
            if (dur <= WAVE_MAX_MS && (now - *last_wave_ms) >= WAVE_COOLDOWN_MS) {
                *last_wave_ms = now;
                LOGI("ap3216c: wave gesture (dur=%lld ms)", (long long)dur);
                post_event(app, EV_GESTURE_WAVE);
            }
        } else if ((now - *prox_t0) > WAVE_MAX_MS) {
            *prox_state = 2;    /* 手一直挡着：不算挥手，等离开后再复位 */
        }
    } else {
        if ((int)ps <= th) {
            *prox_state = 0;
        }
    }
}

void *sensor_thread_main(void *arg)
{
    app_t *app = (app_t *)arg;
    icm20608_t icm;
    ap3216c_t ap;
    int ap_ok;
    float ax0 = 0.0f, ay0 = 0.0f;
    uint32_t seq = 0;
    uint32_t light_seq = 0;
    uint32_t tick = 0;
    uint32_t fail_cnt = 0;
    int64_t next_ms;
    int64_t last_shake_ms = -1000000;
    int64_t last_wave_ms = -1000000;
    int64_t ps_prox_t0 = 0;
    int ps_prox_state = 0;
    int ps_baseline = -1;
    int shake_cnt = 0;

    pthread_setname_np(pthread_self(), "sensor");

    if (icm20608_open(&icm) != 0) {
        app_thread_ready(app, TID_SENSOR, 0, "open /dev/icm20608 failed");
        return NULL;
    }
    state_set_device(app, DEV_ICM20608, 1);

    ap_ok = (ap3216c_open(&ap) == 0);
    state_set_device(app, DEV_AP3216C, ap_ok);
    if (!ap_ok) {
        LOGW("sensor: ap3216c not available, light/gesture disabled");
    }

    calibrate_zero(&icm, &ax0, &ay0);
    LOGI("icm20608: zero offset ax0=%.4f ay0=%.4f g", ax0, ay0);

    app_thread_ready(app, TID_SENSOR, 1, ap_ok ? "icm20608+ap3216c" : "icm20608 only");

    next_ms = app_now_ms();

    while (!app_is_stopping(app)) {
        int raw[7];

        next_ms += IMU_PERIOD_MS;
        tick++;

        /* 手动校准请求（UI 按钮 / 网页命令） */
        if (state_take_calib_request(app)) {
            calibrate_zero(&icm, &ax0, &ay0);
            LOGI("icm20608: recalibrated ax0=%.4f ay0=%.4f g", ax0, ay0);
            post_event(app, EV_CALIB_DONE);
        }

        if (icm20608_read_raw(&icm, raw) == 0) {
            float rax = (float)raw[3] / 2048.0f - ax0;
            float ray = (float)raw[4] / 2048.0f - ay0;
            float raz = (float)raw[5] / 2048.0f;
            float ax, ay;
            imu_sample_t s;

            fail_cnt = 0;

            if (app->cfg.swap_xy) {
                ax = ray;
                ay = rax;
            } else {
                ax = rax;
                ay = ray;
            }
            if (app->cfg.flip_x) ax = -ax;
            if (app->cfg.flip_y) ay = -ay;

            memset(&s, 0, sizeof(s));
            s.seq       = ++seq;
            s.ts_ms     = app_now_ms();
            s.ax        = ax;
            s.ay        = ay;
            s.az        = raz;
            s.gx        = (float)raw[0] / 16.4f;
            s.gy        = (float)raw[1] / 16.4f;
            s.gz        = (float)raw[2] / 16.4f;
            s.temp_c    = ((float)raw[6] - 25.0f) / 326.8f + 25.0f;
            s.mag       = sqrtf(ax * ax + ay * ay + raz * raz);
            s.roll_deg  = atan2f(ay, raz) * RAD2DEG;
            s.pitch_deg = atan2f(ax, raz) * RAD2DEG;
            s.valid     = 1;

            /* 晃动报警：模值明显偏离 1g，连续 2 拍触发，冷却 2s */
            if (fabsf(s.mag - 1.0f) > SHAKE_DELTA_G) {
                shake_cnt++;
                if (shake_cnt >= SHAKE_SAMPLES &&
                    (s.ts_ms - last_shake_ms) >= SHAKE_COOLDOWN_MS) {
                    last_shake_ms = s.ts_ms;
                    shake_cnt = 0;
                    LOGI("icm20608: shake alert (mag=%.2f g)", s.mag);
                    post_event(app, EV_SHAKE_ALERT);
                }
            } else {
                shake_cnt = 0;
            }

            state_update_imu(app, &s);
        } else {
            fail_cnt++;
            if (fail_cnt == 1 || (fail_cnt % 50) == 0) {
                LOGW("icm20608: read failed (%u)", (unsigned)fail_cnt);
            }
        }

        /* AP3216C 10Hz */
        if (ap_ok && (tick % AP_TICKS) == 0) {
            ap3216c_poll(app, &ap, &light_seq, &ps_baseline, &ps_prox_state,
                         &ps_prox_t0, &last_wave_ms);
        }

        {
            int64_t now = app_now_ms();
            if (next_ms > now) {
                usleep((useconds_t)((next_ms - now) * 1000));
            } else {
                next_ms = now;      /* 落后就重新对齐，不补拍 */
            }
        }
    }

    if (ap_ok) {
        ap3216c_close(&ap);
    }
    state_set_device(app, DEV_AP3216C, 0);
    state_set_device(app, DEV_ICM20608, 0);
    icm20608_close(&icm);
    LOGI("sensor thread exit");
    return NULL;
}
