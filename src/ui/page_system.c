#include "ui/page.h"
#include "ui/ui.h"
#include "app.h"

#include <stdio.h>
#include <string.h>
#include <stdlib.h>
#include <ifaddrs.h>
#include <netinet/in.h>
#include <arpa/inet.h>
#include <sys/socket.h>

/*
 * SYSTEM 页（阶段 7）：
 *   - 左上「设备状态」：8 个设备的在线状态（绿点 正常 / 红点 异常），触摸行附带设备名
 *   - 右上「网络统计」：IP 地址、HTTP 地址、请求数、运行时间、帧率、事件数、报警数、版本
 *   - 底部三个触摸按钮：重新校准 / 测试蜂鸣器 / 测试红灯
 *       -> 全部调用 ui_apply_command()，与网页控制、KEY0 走同一条命令路径
 *   - IP 用 getifaddrs() 获取（优先 eth0，否则第一个非 loopback IPv4），5 秒刷新一次缓存
 */

static char    g_ip[32];
static int64_t g_ip_at = -1000000;

static int query_ipv4(char *out, size_t outlen)
{
    struct ifaddrs *ifa = NULL;
    struct ifaddrs *p;
    char first[32] = "";
    int ok = 0;

    if (getifaddrs(&ifa) != 0) return 0;

    for (p = ifa; p; p = p->ifa_next) {
        struct sockaddr_in *sin;

        if (!p->ifa_addr || p->ifa_addr->sa_family != AF_INET) continue;
        if (strcmp(p->ifa_name, "lo") == 0) continue;

        sin = (struct sockaddr_in *)p->ifa_addr;
        if (!first[0]) {
            inet_ntop(AF_INET, &sin->sin_addr, first, sizeof(first));
        }
        if (strcmp(p->ifa_name, "eth0") == 0) {
            inet_ntop(AF_INET, &sin->sin_addr, out, (socklen_t)outlen);
            ok = 1;
            break;
        }
    }

    if (!ok && first[0]) {
        snprintf(out, outlen, "%s", first);
        ok = 1;
    }

    freeifaddrs(ifa);
    return ok;
}

static void ip_refresh(int force)
{
    int64_t now = app_now_ms();

    if (!force && now - g_ip_at < 5000) return;
    g_ip_at = now;
    if (!query_ipv4(g_ip, sizeof(g_ip))) {
        g_ip[0] = '\0';
    }
}

static void format_uptime(int64_t ms, char *buf, size_t len)
{
    long s = (long)(ms / 1000);
    long h = s / 3600;
    long m = (s % 3600) / 60;
    long ss = s % 60;

    snprintf(buf, len, "%02ld:%02ld:%02ld", h, m, ss);
}

static void draw_card(gfx_t *g, const theme_palette_t *th, int x, int y, int w, int h,
                      const char *title)
{
    gfx_fill_rect(g, x, y, w, h, th->panel);
    gfx_rect_border(g, x, y, w, h, 2, th->border);
    gfx_text_zh(g, x + 16, y + 12, 1, th->accent, title);
    gfx_fill_rect(g, x + 12, y + 36, w - 24, 1, th->border);
}

static void draw_button(gfx_t *g, const theme_palette_t *th, int x, int y, int w, int h,
                        const char *label, uint32_t bord, uint32_t txt)
{
    int tw = gfx_text_zh_width(label, 2);

    gfx_fill_rect(g, x, y, w, h, th->panel_hi);
    gfx_rect_border(g, x, y, w, h, 2, bord);
    gfx_text_zh(g, x + (w - tw) / 2, y + (h - 32) / 2, 2, txt, label);
}

void page_system_enter(app_t *app)
{
    (void)app;
    ip_refresh(1);
}

void page_system_leave(app_t *app)
{
    (void)app;
}

void page_system_tick(app_t *app, const app_snapshot_t *snap, float dt_s)
{
    (void)app;
    (void)snap;
    (void)dt_s;
    ip_refresh(0);
}

void page_system_touch(app_t *app, const app_snapshot_t *snap, int x, int y)
{
    static const ui_cmd_t CMDS[3] = { CMD_CALIBRATE, CMD_BEEP_TEST, CMD_TEST_LED };
    int i;

    (void)snap;

    if (y < SYS_BTN_Y || y >= SYS_BTN_Y + SYS_BTN_H) return;

    for (i = 0; i < 3; i++) {
        int bx = SYS_BTN_X(i);
        if (x >= bx && x < bx + SYS_BTN_W) {
            ui_apply_command(app, CMDS[i], 0);
            return;
        }
    }
}

void page_system_draw(app_t *app, const app_snapshot_t *snap, gfx_t *g,
                      const theme_palette_t *th)
{
    static const char *DEV_LABEL[DEV_COUNT] = {
        "FB0", "六轴传感器", "光感", "蜂鸣器",
        "红灯", "按键", "触摸", "HTTP"
    };
    static const char *NET_KEYS[8] = {
        "IP 地址", "HTTP 地址", "请求数", "运行时间",
        "帧率", "事件数", "报警数", "版本"
    };
    char vals[8][64];
    int i;

    /* ==================== 左上：设备状态 ==================== */
    draw_card(g, th, 16, 74, 488, 320, "设备状态");

    for (i = 0; i < DEV_COUNT; i++) {
        int ry = 120 + i * 34;
        int ok = snap->dev_ok[i] ? 1 : 0;
        char right[64];
        int rw;

        gfx_fill_circle(g, 42, ry + 8, 5, ok ? th->green : th->red);
        gfx_text_zh(g, 60, ry, 1, th->text, DEV_LABEL[i]);

        if (i == DEV_TOUCH && snap->touch_name[0]) {
            snprintf(right, sizeof(right), "%s %s",
                     ok ? "正常" : "异常", snap->touch_name);
        } else {
            snprintf(right, sizeof(right), "%s", ok ? "正常" : "异常");
        }
        rw = gfx_text_zh_width(right, 1);
        gfx_text_zh(g, 488 - rw, ry, 1, ok ? th->green : th->red, right);
    }

    /* ==================== 右上：网络统计 ==================== */
    draw_card(g, th, 520, 74, 488, 320, "网络统计");

    snprintf(vals[0], sizeof(vals[0]), "%s", g_ip[0] ? g_ip : "无IP");
    if (app->cfg.http_port > 0 && snap->dev_ok[DEV_HTTP]) {
        snprintf(vals[1], sizeof(vals[1]), "http://%s:%d/",
                 g_ip[0] ? g_ip : "127.0.0.1", app->cfg.http_port);
    } else {
        snprintf(vals[1], sizeof(vals[1]), "%s",
                 app->cfg.http_port <= 0 ? "OFF" : "异常");
    }
    snprintf(vals[2], sizeof(vals[2]), "%u", (unsigned)snap->http_requests);
    format_uptime(snap->uptime_ms, vals[3], sizeof(vals[3]));
    snprintf(vals[4], sizeof(vals[4]), "%u", (unsigned)snap->fps);
    snprintf(vals[5], sizeof(vals[5]), "%u", (unsigned)snap->events_total);
    snprintf(vals[6], sizeof(vals[6]), "%u", (unsigned)snap->alerts);
    snprintf(vals[7], sizeof(vals[7]), "v%s", APP_VERSION);

    for (i = 0; i < 8; i++) {
        int ry = 120 + i * 34;
        int vw = gfx_text_zh_width(vals[i], 1);

        gfx_text_zh(g, 536, ry, 1, th->text_dim, NET_KEYS[i]);
        gfx_text_zh(g, 992 - vw, ry, 1, th->text, vals[i]);
    }

    /* ==================== 底部：三个自测按钮 ==================== */
    draw_button(g, th, SYS_BTN_X(0), SYS_BTN_Y, SYS_BTN_W, SYS_BTN_H,
                "重新校准", th->accent, th->text);
    draw_button(g, th, SYS_BTN_X(1), SYS_BTN_Y, SYS_BTN_W, SYS_BTN_H,
                "测试蜂鸣器", th->orange, th->text);
    draw_button(g, th, SYS_BTN_X(2), SYS_BTN_Y, SYS_BTN_W, SYS_BTN_H,
                "测试红灯", th->orange, th->text);

    /* 底部小字 */
    {
        const char *ver = "posture_terminal " APP_VERSION;
        int tw = gfx_text_zh_width(ver, 1);
        gfx_text_zh(g, (g->w - tw) / 2, 556, 1, th->text_dim, ver);
    }
}
