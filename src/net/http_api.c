#include "net/http_api.h"
#include "net/web_page.h"
#include "app.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <math.h>

/*
 * HTTP 业务 API
 *   /api/status  : 从 state_snapshot() 拿一份值拷贝，拼 JSON
 *   /api/control : 校验命令 -> 投递 EV_WEB_CMD（ev.x = ui_cmd_t, ev.y = 参数）
 *                  真正的执行在 UI 线程 ui_apply_command() 里，和触摸/KEY0 完全一致
 */

static double jf(float v)
{
    return isfinite((double)v) ? (double)v : 0.0;
}

static int jcat(char *buf, size_t cap, int off, const char *fmt, ...)
{
    va_list ap;
    int n;

    if (off < 0) return 0;
    if ((size_t)off >= cap) return (int)cap - 1;

    va_start(ap, fmt);
    n = vsnprintf(buf + off, cap - (size_t)off, fmt, ap);
    va_end(ap);

    if (n < 0) return off;
    if ((size_t)(off + n) >= cap) return (int)cap - 1;
    return off + n;
}

static void http_api_status(app_t *app, int fd)
{
    app_snapshot_t snap;
    char buf[2048];
    int off = 0;

    state_snapshot(app, &snap);

    off = jcat(buf, sizeof(buf), off, "{");
    off = jcat(buf, sizeof(buf), off,
               "\"app\":\"%s\",\"ver\":\"%s\",\"uptime_ms\":%lld,",
               APP_NAME, APP_VERSION, (long long)snap.uptime_ms);
    off = jcat(buf, sizeof(buf), off,
               "\"page\":\"%s\",\"theme\":\"%s\",\"theme_mode\":\"%s\",\"fps\":%u,",
               page_name(snap.page), theme_name(snap.theme),
               theme_mode_name(snap.theme_mode), (unsigned)snap.fps);

    off = jcat(buf, sizeof(buf), off,
               "\"imu\":{\"valid\":%s,\"ax\":%.3f,\"ay\":%.3f,\"az\":%.3f,"
               "\"gx\":%.1f,\"gy\":%.1f,\"gz\":%.1f,"
               "\"roll\":%.1f,\"pitch\":%.1f,\"mag\":%.2f,\"temp\":%.1f},",
               snap.imu.valid ? "true" : "false",
               jf(snap.imu.ax), jf(snap.imu.ay), jf(snap.imu.az),
               jf(snap.imu.gx), jf(snap.imu.gy), jf(snap.imu.gz),
               jf(snap.imu.roll_deg), jf(snap.imu.pitch_deg),
               jf(snap.imu.mag), jf(snap.imu.temp_c));

    off = jcat(buf, sizeof(buf), off,
               "\"light\":{\"valid\":%s,\"ir\":%u,\"als\":%u,\"ps\":%u},",
               snap.light.valid ? "true" : "false",
               (unsigned)snap.light.ir, (unsigned)snap.light.als,
               (unsigned)snap.light.ps);

    off = jcat(buf, sizeof(buf), off,
               "\"game\":{\"state\":\"%s\",\"level\":%d,\"level_name\":\"%s\","
               "\"score\":%d,\"stars\":%d,\"time_s\":%d},",
               game_state_name(snap.game.state), snap.game.level + 1,
               snap.game.level_name, snap.game.score, snap.game.stars,
               snap.game.time_s);

    off = jcat(buf, sizeof(buf), off,
               "\"alerts\":%u,\"events\":%u,\"ev_overflow\":%u,",
               (unsigned)snap.alerts, (unsigned)snap.events_total,
               (unsigned)snap.ev_overflow);

    off = jcat(buf, sizeof(buf), off,
               "\"devices\":{\"fb\":%s,\"icm20608\":%s,\"ap3216c\":%s,"
               "\"beep\":%s,\"gpioled\":%s,\"key0\":%s,\"touch\":%s,\"http\":%s,"
               "\"touch_name\":\"%s\"},",
               snap.dev_ok[DEV_FB]       ? "true" : "false",
               snap.dev_ok[DEV_ICM20608] ? "true" : "false",
               snap.dev_ok[DEV_AP3216C]  ? "true" : "false",
               snap.dev_ok[DEV_BEEP]     ? "true" : "false",
               snap.dev_ok[DEV_GPIOLED]  ? "true" : "false",
               snap.dev_ok[DEV_KEY0]     ? "true" : "false",
               snap.dev_ok[DEV_TOUCH]    ? "true" : "false",
               snap.dev_ok[DEV_HTTP]     ? "true" : "false",
               snap.touch_name);

    off = jcat(buf, sizeof(buf), off, "\"http_requests\":%u}",
               (unsigned)snap.http_requests);

    http_send_json(fd, 200, buf);
}

static int parse_page(const char *s)
{
    if (strcmp(s, "0") == 0 || strcmp(s, "monitor") == 0) return PAGE_MONITOR;
    if (strcmp(s, "1") == 0 || strcmp(s, "ball") == 0)    return PAGE_BALL;
    if (strcmp(s, "2") == 0 || strcmp(s, "system") == 0)  return PAGE_SYSTEM;
    return -1;
}

static int parse_theme(const char *s)
{
    if (strcmp(s, "0") == 0 || strcmp(s, "auto") == 0)  return THEME_MODE_AUTO;
    if (strcmp(s, "1") == 0 || strcmp(s, "day") == 0)   return THEME_MODE_DAY;
    if (strcmp(s, "2") == 0 || strcmp(s, "night") == 0) return THEME_MODE_NIGHT;
    return -1;
}

static void http_api_control(app_t *app, const http_request_t *req, int fd)
{
    char cmd[32] = "";
    char arg[64] = "";
    int has_arg;
    ui_cmd_t ucmd = CMD_NONE;
    int uarg = 0;
    app_event_t ev;
    char resp[96];

    if (!http_query_get(req->query, "cmd", cmd, sizeof(cmd))) {
        http_send_json(fd, 400, "{\"ok\":false,\"err\":\"missing cmd\"}");
        return;
    }
    has_arg = http_query_get(req->query, "arg", arg, sizeof(arg));

    if (strcmp(cmd, "next") == 0) {
        ucmd = CMD_PAGE_NEXT;
    } else if (strcmp(cmd, "page") == 0) {
        int p = has_arg ? parse_page(arg) : -1;
        if (p < 0) {
            http_send_json(fd, 400, "{\"ok\":false,\"err\":\"bad arg\"}");
            return;
        }
        ucmd = CMD_PAGE_SET;
        uarg = p;
    } else if (strcmp(cmd, "theme") == 0) {
        int m = has_arg ? parse_theme(arg) : -1;
        if (m < 0) {
            http_send_json(fd, 400, "{\"ok\":false,\"err\":\"bad arg\"}");
            return;
        }
        ucmd = CMD_THEME_SET;
        uarg = m;
    } else if (strcmp(cmd, "calibrate") == 0) {
        ucmd = CMD_CALIBRATE;
    } else if (strcmp(cmd, "game") == 0) {
        if (!has_arg) {
            http_send_json(fd, 400, "{\"ok\":false,\"err\":\"bad arg\"}");
            return;
        }
        if (strcmp(arg, "start") == 0)      ucmd = CMD_GAME_START;
        else if (strcmp(arg, "reset") == 0) ucmd = CMD_GAME_RESET;
        else if (strcmp(arg, "pause") == 0) ucmd = CMD_GAME_PAUSE;
        else {
            http_send_json(fd, 400, "{\"ok\":false,\"err\":\"bad arg\"}");
            return;
        }
    } else if (strcmp(cmd, "beep") == 0) {
        ucmd = CMD_BEEP_TEST;
    } else if (strcmp(cmd, "led") == 0) {
        ucmd = CMD_TEST_LED;
    } else {
        http_send_json(fd, 400, "{\"ok\":false,\"err\":\"unknown cmd\"}");
        return;
    }

    memset(&ev, 0, sizeof(ev));
    ev.type = EV_WEB_CMD;
    ev.ts_ms = app_now_ms();
    ev.x = (int)ucmd;
    ev.y = uarg;

    if (state_post_event(app, &ev) != 0) {
        http_send_json(fd, 503, "{\"ok\":false,\"err\":\"stopping\"}");
        return;
    }

    snprintf(resp, sizeof(resp), "{\"ok\":true,\"cmd\":\"%s\"}", cmd);
    http_send_json(fd, 200, resp);
}

int http_api_route(void *ctx, const http_request_t *req, int client_fd)
{
    app_t *app = (app_t *)ctx;

    state_inc_http_requests(app);
    LOGD("http: %s %s%s%s", req->method, req->path,
         req->query[0] ? "?" : "", req->query);

    if (strcmp(req->path, "/") == 0 || strcmp(req->path, "/index.html") == 0) {
        http_send_response(client_fd, 200, "text/html; charset=utf-8",
                           WEB_PAGE_HTML, strlen(WEB_PAGE_HTML));
        return 1;
    }
    if (strcmp(req->path, "/api/status") == 0) {
        http_api_status(app, client_fd);
        return 1;
    }
    if (strcmp(req->path, "/api/control") == 0) {
        http_api_control(app, req, client_fd);
        return 1;
    }
    return 0;
}
