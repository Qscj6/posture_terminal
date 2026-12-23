#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <signal.h>

#include "app.h"
#include "selftest.h"

/* app_t 比较大（快照 + 事件队列），放静态区，不占主线程栈 */
static app_t g_app;

static void on_signal(int sig)
{
    (void)sig;
    g_stop = 1;     /* 信号处理函数里只做这一件事（异步信号安全） */
}

static void usage(const char *prog)
{
    printf("Usage: %s [options]\n", prog);
    printf("  -s, -x, -y              IMU 轴映射（沿用 gravity_ball：实测用 -x）\n");
    printf("  --fps N                 UI 帧率 15..60（默认 %d）\n", DEFAULT_FPS);
    printf("  --http-port PORT        HTTP 端口，0 关闭（默认 %d）\n", DEFAULT_HTTP_PORT);
    printf("  --no-http               不启动 HTTP 线程\n");
    printf("  --no-touch              不启用触摸（仍轮询 KEY0）\n");
    printf("  --touch-dev PATH        指定触摸设备节点（默认自动探测）\n");
    printf("  --touch-swap            触摸 X/Y 交换\n");
    printf("  --touch-flip-x          触摸 X 反向\n");
    printf("  --touch-flip-y          触摸 Y 反向\n");
    printf("  --als-night N           ALS 夜间阈值（默认 40）\n");
    printf("  --als-day N             ALS 日间阈值（默认 80）\n");
    printf("  --ps-delta N            挥手判定增量（默认 60）\n");
    printf("  --auto-theme            启用光照自动切换主题（默认固定夜间）\n");
    printf("  --theme-day             启动时固定日间主题\n");
    printf("  --theme-night           启动时固定夜间主题（默认）\n");
    printf("  --wave                  启用接近传感器挥手切页（默认关闭）\n");
    printf("  --no-wave               关闭接近传感器挥手切页\n");
    printf("  --log-level N           日志级别 0=E 1=W 2=I 3=D（默认 2）\n");
    printf("  --selftest              运行状态/事件队列自测后退出\n");
    printf("  -h, --help              显示本帮助\n");
}

static int need_arg(int i, int argc, const char *opt)
{
    if (i + 1 >= argc) {
        fprintf(stderr, "option %s requires an argument\n", opt);
        return -1;
    }
    return 0;
}

static int parse_args(int argc, char **argv, app_config_t *cfg, int *selftest)
{
    int i;

    app_config_defaults(cfg);
    *selftest = 0;

    for (i = 1; i < argc; i++) {
        const char *a = argv[i];

        if (strcmp(a, "-s") == 0) cfg->swap_xy = 1;
        else if (strcmp(a, "-x") == 0) cfg->flip_x = 1;
        else if (strcmp(a, "-y") == 0) cfg->flip_y = 1;
        else if (strcmp(a, "-h") == 0 || strcmp(a, "--help") == 0) {
            usage(argv[0]);
            exit(0);
        }
        else if (strcmp(a, "--selftest") == 0) *selftest = 1;
        else if (strcmp(a, "--no-http") == 0) cfg->http_port = 0;
        else if (strcmp(a, "--no-touch") == 0) cfg->touch_enable = 0;
        else if (strcmp(a, "--touch-swap") == 0) cfg->touch_swap = 1;
        else if (strcmp(a, "--touch-flip-x") == 0) cfg->touch_flip_x = 1;
        else if (strcmp(a, "--touch-flip-y") == 0) cfg->touch_flip_y = 1;
        else if (strcmp(a, "--fps") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            cfg->fps = atoi(argv[++i]);
        }
        else if (strcmp(a, "--http-port") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            cfg->http_port = atoi(argv[++i]);
        }
        else if (strcmp(a, "--touch-dev") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            snprintf(cfg->touch_dev, sizeof(cfg->touch_dev), "%s", argv[++i]);
        }
        else if (strcmp(a, "--als-night") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            cfg->als_night_th = atoi(argv[++i]);
        }
        else if (strcmp(a, "--als-day") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            cfg->als_day_th = atoi(argv[++i]);
        }
        else if (strcmp(a, "--ps-delta") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            cfg->ps_delta = atoi(argv[++i]);
        }
        else if (strcmp(a, "--auto-theme") == 0) cfg->init_theme_mode = THEME_MODE_AUTO;
        else if (strcmp(a, "--theme-day") == 0) cfg->init_theme_mode = THEME_MODE_DAY;
        else if (strcmp(a, "--theme-night") == 0) cfg->init_theme_mode = THEME_MODE_NIGHT;
        else if (strcmp(a, "--wave") == 0) cfg->wave_enable = 1;
        else if (strcmp(a, "--no-wave") == 0) cfg->wave_enable = 0;
        else if (strcmp(a, "--log-level") == 0) {
            if (need_arg(i, argc, a) != 0) return -1;
            cfg->log_level = atoi(argv[++i]);
        }
        else {
            fprintf(stderr, "unknown option: %s\n", a);
            usage(argv[0]);
            return -1;
        }
    }

    /* 参数合法性兜底 */
    if (cfg->fps < 5)  cfg->fps = 5;
    if (cfg->fps > 60) cfg->fps = 60;
    if (cfg->http_port < 0 || cfg->http_port > 65535) {
        fprintf(stderr, "invalid --http-port\n");
        return -1;
    }
    if (cfg->als_day_th <= cfg->als_night_th) {
        fprintf(stderr, "--als-day must be > --als-night\n");
        return -1;
    }
    if (cfg->ps_delta <= 0) cfg->ps_delta = 1;

    return 0;
}

int main(int argc, char **argv)
{
    app_config_t cfg;
    int selftest = 0;

    if (parse_args(argc, argv, &cfg, &selftest) != 0) return 1;

    if (selftest) return selftest_run();

    log_set_level(cfg.log_level);

    signal(SIGINT,  on_signal);
    signal(SIGTERM, on_signal);
    signal(SIGPIPE, SIG_IGN);

    if (app_init(&g_app, &cfg) != 0) {
        LOGE("app_init failed");
        return 1;
    }

    LOGI("%s v%s starting (fps=%d, http=%d, imu: swap=%d flip_x=%d flip_y=%d)",
         APP_NAME, APP_VERSION, cfg.fps, cfg.http_port,
         cfg.swap_xy, cfg.flip_x, cfg.flip_y);

    if (app_start(&g_app) != 0) {
        LOGE("app_start failed");
        app_destroy(&g_app);
        return 1;
    }

    if (app_wait_ready(&g_app, 3000) != 0) {
        LOGE("startup handshake failed, exiting");
        app_request_stop(&g_app);
        app_join(&g_app);
        app_destroy(&g_app);
        return 1;
    }

    LOGI("all threads ready, press Ctrl+C to quit");

    while (!g_stop) {
        usleep(50 * 1000);
    }

    LOGI("stop requested, shutting down...");
    app_request_stop(&g_app);
    app_join(&g_app);
    app_destroy(&g_app);

    LOGI("bye");
    return 0;
}
