#include "selftest.h"
#include "app.h"
#include "core/state.h"

#include <stdio.h>
#include <string.h>

/*
 * 不依赖任何硬件和线程的自测：验证 state.c / app.c 的基础行为。
 * 用 `./posture_terminal_host --selftest`（无开发板时）或板上直接运行均可。
 */

static int g_fails;

static void check(int cond, const char *name)
{
    if (cond) {
        printf("  [ OK ] %s\n", name);
    } else {
        printf("  [FAIL] %s\n", name);
        g_fails++;
    }
}

static app_event_t make_event(event_type_t type, int x, int y, int arg)
{
    app_event_t ev;

    memset(&ev, 0, sizeof(ev));
    ev.type = type;
    ev.x = x;
    ev.y = y;
    ev.arg = arg;
    return ev;
}

int selftest_run(void)
{
    static app_t app;
    app_config_t cfg;
    app_snapshot_t snap;
    app_event_t ev;
    imu_sample_t imu;
    light_sample_t light;
    game_status_t game;
    int i, ok, rc;

    g_fails = 0;
    printf("posture_terminal selftest\n");

    app_config_defaults(&cfg);
    log_set_level(LOG_LEVEL_WARN);

    check(cfg.fps == DEFAULT_FPS && cfg.http_port == DEFAULT_HTTP_PORT, "config defaults");
    check(cfg.als_day_th > cfg.als_night_th && cfg.ps_delta > 0, "config thresholds");

    if (app_init(&app, &cfg) != 0) {
        printf("  [FAIL] app_init\n");
        return 1;
    }

    /* 1. 默认快照 */
    state_snapshot(&app, &snap);
    check(snap.page == PAGE_MONITOR, "snapshot default page = monitor");
    check(snap.theme_mode == cfg.init_theme_mode && snap.theme == THEME_NIGHT, "snapshot default theme");
    check(snap.dev_ok[DEV_TOUCH] == 0 && snap.imu.valid == 0, "snapshot default dev/imu");
    check(snap.uptime_ms >= 0, "snapshot uptime_ms");

    /* 2. 事件队列 FIFO */
    for (i = 0; i < 5; i++) {
        ev = make_event(EV_TOUCH_DOWN, i, 0, 0);
        state_post_event(&app, &ev);
    }
    ok = 1;
    for (i = 0; i < 5; i++) {
        rc = state_wait_event(&app, &ev, 0);
        if (rc != 0 || ev.type != EV_TOUCH_DOWN || ev.x != i) ok = 0;
    }
    check(ok, "event queue FIFO order");
    check(state_wait_event(&app, &ev, 0) == -1, "event queue empty after drain");

    /* 3. 队列满：丢最旧 + ev_overflow 计数 */
    for (i = 0; i < EVENT_QUEUE_CAP + 8; i++) {
        ev = make_event(EV_TOUCH_MOVE, i, 0, 0);
        state_post_event(&app, &ev);
    }
    state_snapshot(&app, &snap);
    check(snap.ev_overflow == 8, "overflow counter == 8");
    rc = state_wait_event(&app, &ev, 0);
    check(rc == 0 && ev.x == 8, "overflow drops oldest (first is 8)");
    for (i = 1; i < EVENT_QUEUE_CAP; i++) {
        state_wait_event(&app, &ev, 0);
    }
    check(ev.x == EVENT_QUEUE_CAP + 7, "last event preserved");

    /* 4. 超时等待 */
    {
        int64_t t0 = app_now_ms();
        rc = state_wait_event(&app, &ev, 20);
        int64_t dt = app_now_ms() - t0;
        check(rc == -1 && dt >= 15, "wait_event timeout ~20ms");
    }

    /* 5. IMU 快照 + 波形环 */
    memset(&imu, 0, sizeof(imu));
    imu.seq = 7;
    imu.ax = 0.5f;
    imu.ay = -0.25f;
    imu.az = 1.0f;
    imu.valid = 1;
    state_update_imu(&app, &imu);
    state_snapshot(&app, &snap);
    check(snap.imu.valid && snap.imu.seq == 7, "imu snapshot update");
    check(snap.hist_count == 1 && snap.hist_head == 1, "hist push count/head");
    check(snap.hist[0].x_mg == 500 && snap.hist[0].y_mg == -250 &&
          snap.hist[0].z_mg == 1000, "hist mg conversion");

    /* 6. AP3216C 快照 */
    memset(&light, 0, sizeof(light));
    light.ir = 1;
    light.als = 2;
    light.ps = 3;
    light.valid = 1;
    state_update_light(&app, &light);
    state_snapshot(&app, &snap);
    check(snap.light.valid && snap.light.ps == 3, "light snapshot update");

    /* 7. 设备状态 / 触摸名 / 视图 / 游戏 */
    state_set_device(&app, DEV_TOUCH, 1);
    state_set_touch_name(&app, "gt9147");
    state_set_view(&app, PAGE_SYSTEM, THEME_MODE_NIGHT, THEME_NIGHT);
    memset(&game, 0, sizeof(game));
    game.state = GAME_RUNNING;
    game.level = 2;
    game.score = 150;
    snprintf(game.level_name, sizeof(game.level_name), "%s", "L3 TRAPS");
    state_update_game(&app, &game);
    state_snapshot(&app, &snap);
    check(snap.dev_ok[DEV_TOUCH] == 1, "device ok flag");
    check(strcmp(snap.touch_name, "gt9147") == 0, "touch name");
    check(snap.page == PAGE_SYSTEM && snap.theme_mode == THEME_MODE_NIGHT, "view update");
    check(snap.game.state == GAME_RUNNING && snap.game.score == 150, "game status update");

    /* 8. 校准请求：置位一次，取走清零 */
    state_request_calib(&app);
    check(state_take_calib_request(&app) == 1, "calib request set");
    check(state_take_calib_request(&app) == 0, "calib request cleared");

    /* 9. 停止后：事件接口全部失效，等待立即返回 */
    app_request_stop(&app);
    ev = make_event(EV_KEY0, 0, 0, 0);
    check(state_post_event(&app, &ev) == -1, "post rejected after stop");
    {
        int64_t t0 = app_now_ms();
        rc = state_wait_event(&app, &ev, 1000);
        check(rc == -1 && (app_now_ms() - t0) < 100, "wait returns immediately after stop");
    }

    app_destroy(&app);

    if (g_fails == 0) {
        printf("SELFTEST PASS\n");
        return 0;
    }
    printf("SELFTEST FAILED (%d checks)\n", g_fails);
    return 1;
}
