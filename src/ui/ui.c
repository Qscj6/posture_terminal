#include "ui/ui.h"
#include "ui/page.h"
#include "ui/gfx.h"
#include "ui/theme.h"
#include "hal/fbdev.h"
#include "app.h"
#include "core/feedback.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>
#include <unistd.h>

/*
 * UI 线程（阶段 3）：
 *   - 独占 /dev/fb0（ARM）或内存显存 + BMP 导出（host）
 *   - 唯一消费事件队列的线程；KEY0 / 触摸 / 网页命令统一汇入 ui_apply_command
 *   - 顶栏：标题 + 状态 + 三个页签（监测 / 体感 / 系统），点页签切页
 *   - 页面与游戏状态只在 UI 线程里修改，所以不需要加锁
 */

typedef struct {
    app_t    *app;
    page_id_t page;
    theme_t   theme;
    char      toast[64];
    int64_t   toast_until_ms;
} ui_state_t;

static ui_state_t g_ui;

static void ui_toast(const char *fmt, ...)
{
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(g_ui.toast, sizeof(g_ui.toast), fmt, ap);
    va_end(ap);
    g_ui.toast_until_ms = app_now_ms() + 1500;
}

static void ui_enter_page(app_t *app, page_id_t p)
{
    switch (p) {
    case PAGE_MONITOR: page_dashboard_enter(app); break;
    case PAGE_BALL:    page_game_enter(app); break;
    case PAGE_SYSTEM:  page_system_enter(app); break;
    default: break;
    }
}

static void ui_leave_page(app_t *app, page_id_t p)
{
    switch (p) {
    case PAGE_MONITOR: page_dashboard_leave(app); break;
    case PAGE_BALL:    page_game_leave(app); break;
    case PAGE_SYSTEM:  page_system_leave(app); break;
    default: break;
    }
}

static void ui_goto_page(app_t *app, page_id_t p)
{
    if ((int)p < 0 || p >= PAGE_COUNT) return;
    if (p == g_ui.page) return;

    ui_leave_page(app, g_ui.page);
    g_ui.page = p;
    ui_enter_page(app, p);
    LOGI("ui: page -> %s", page_name(p));
    feedback_post(app, FB_CLICK);
}

/*
 * 命令统一入口：触摸按钮 / KEY0 / 网页命令（EV_WEB_CMD）都走这里。
 * 只在 UI 线程中调用。
 */
void ui_apply_command(struct app *app, ui_cmd_t cmd, int arg)
{
    switch (cmd) {
    case CMD_PAGE_NEXT:
        ui_goto_page(app, (page_id_t)(((int)g_ui.page + 1) % PAGE_COUNT));
        break;

    case CMD_PAGE_SET:
        ui_goto_page(app, (page_id_t)arg);
        break;

    case CMD_THEME_SET: {
        theme_mode_t m;
        const char *name;

        if (arg == THEME_MODE_DAY) {
            m = THEME_MODE_DAY;
            name = "日间";
        } else if (arg == THEME_MODE_NIGHT) {
            m = THEME_MODE_NIGHT;
            name = "夜间";
        } else {
            m = THEME_MODE_AUTO;
            name = "自动";
        }
        state_set_theme_mode(app, m);
        ui_toast("主题:%s", name);
        feedback_post(app, FB_CLICK);
        break;
    }

    case CMD_CALIBRATE:
        state_request_calib(app);
        ui_toast("校准中...");
        break;

    case CMD_GAME_START:
    case CMD_GAME_RESET:
    case CMD_GAME_PAUSE:
        page_game_command(app, cmd, arg);
        break;

    case CMD_BEEP_TEST:
        feedback_post(app, FB_TEST_BEEP);
        ui_toast("测试蜂鸣器");
        break;

    case CMD_TEST_LED:
        feedback_post(app, FB_TEST_LED);
        ui_toast("测试红灯");
        break;

    default:
        LOGD("ui: unknown command %d", (int)cmd);
        break;
    }
}

static void ui_draw_topbar(const app_snapshot_t *snap, gfx_t *g,
                           const theme_palette_t *pal, theme_t theme)
{
    static const char *TAB_LBL[PAGE_COUNT] = { "监测", "体感", "系统" };
    char buf[128];
    int tw, i;
    const char *theme_zh = (theme == THEME_DAY) ? "日间" : "夜间";

    gfx_fill_rect(g, 0, 0, g->w, HUD_H, pal->panel);
    gfx_fill_rect(g, 0, HUD_H - 3, g->w, 3, pal->accent_dim);

    gfx_text_zh(g, 16, 13, 2, pal->text, "姿态监测终端");

    /* 状态文字放在标题和页签之间，右对齐到页签左侧 12px */
    if (g_ui.page == PAGE_BALL) {
        /* 体感页：显示关卡/分数/星星/时间（由 page_game 发布到快照） */
        snprintf(buf, sizeof(buf), "第%d关 %s  分数:%d  星:%d  时间:%dS",
                 snap->game.level + 1, snap->game.level_name,
                 snap->game.score, snap->game.stars, snap->game.time_s);
    } else if (snap->imu.valid) {
        snprintf(buf, sizeof(buf), "%s  温度:%.1fC  帧率:%u",
                 theme_zh, snap->imu.temp_c, (unsigned)snap->fps);
    } else {
        snprintf(buf, sizeof(buf), "%s  无IMU数据  帧率:%u",
                 theme_zh, (unsigned)snap->fps);
    }
    tw = gfx_text_zh_width(buf, 1);
    {
        int sx = UI_TAB_X0 - 12 - tw;
        if (sx < 220) sx = 220;
        gfx_text_zh(g, sx, 21, 1, pal->text_dim, buf);
    }

    /* 三个页签：当前页高亮；命中矩形与常量 UI_TAB_X/UI_TAB_Y/W/H 一致 */
    for (i = 0; i < PAGE_COUNT; i++) {
        int x = UI_TAB_X(i);
        int active = ((int)g_ui.page == i);
        uint32_t fill = active ? pal->accent_dim : pal->panel_hi;
        uint32_t bord = active ? pal->accent : pal->border;
        uint32_t txt  = active ? pal->text : pal->text_dim;
        int lx = x + (UI_TAB_W - gfx_text_zh_width(TAB_LBL[i], 1)) / 2;

        gfx_fill_rect(g, x, UI_TAB_Y, UI_TAB_W, UI_TAB_H, fill);
        gfx_rect_border(g, x, UI_TAB_Y, UI_TAB_W, UI_TAB_H, 2, bord);
        gfx_text_zh(g, lx, UI_TAB_Y + (UI_TAB_H - 16) / 2, 1, txt, TAB_LBL[i]);
    }
}

static void ui_draw_toast(gfx_t *g, const theme_palette_t *pal)
{
    int tw, x, y;

    if (!g_ui.toast[0]) return;
    if (app_now_ms() >= g_ui.toast_until_ms) {
        g_ui.toast[0] = '\0';
        return;
    }

    tw = gfx_text_zh_width(g_ui.toast, 1);
    x = (g->w - tw) / 2;
    y = HUD_H + 14;

    gfx_fill_rect(g, x - 14, y - 6, tw + 28, 28, pal->panel_hi);
    gfx_rect_border(g, x - 14, y - 6, tw + 28, 28, 2, pal->accent);
    gfx_text_zh(g, x, y, 1, pal->text, g_ui.toast);
}

static void ui_handle_touch(app_t *app, int x, int y)
{
    int i;

    /* 顶栏页签：点击即切页（按 DOWN 触发，反馈更灵敏） */
    if (y < HUD_H) {
        for (i = 0; i < PAGE_COUNT; i++) {
            int tx = UI_TAB_X(i);
            if (x >= tx && x < tx + UI_TAB_W &&
                y >= UI_TAB_Y && y < UI_TAB_Y + UI_TAB_H) {
                ui_apply_command(app, CMD_PAGE_SET, i);
                return;
            }
        }
        return;
    }

    /* 内容区：交给当前页处理（页面 touch 需要快照时才临时取一份） */
    {
        app_snapshot_t snap;
        state_snapshot(app, &snap);
        switch (g_ui.page) {
        case PAGE_MONITOR: page_dashboard_touch(app, &snap, x, y); break;
        case PAGE_BALL:    page_game_touch(app, &snap, x, y); break;
        case PAGE_SYSTEM:  page_system_touch(app, &snap, x, y); break;
        default: break;
        }
    }
}

static void ui_handle_event(app_t *app, const app_event_t *ev)
{
    switch (ev->type) {
    case EV_KEY0:
        if (g_ui.page == PAGE_BALL) {
            page_game_key(app);                 /* 游戏内：切关/重开（阶段 4） */
        } else {
            ui_apply_command(app, CMD_PAGE_NEXT, 0);
        }
        break;

    case EV_TOUCH_DOWN:
        ui_handle_touch(app, ev->x, ev->y);
        break;

    case EV_TOUCH_UP:
    case EV_TOUCH_MOVE:
        break;

    case EV_GESTURE_WAVE:                       /* AP3216C 挥手：切下一页（阶段 5 产生） */
        ui_apply_command(app, CMD_PAGE_NEXT, 0);
        break;

    case EV_SHAKE_ALERT:                        /* 晃动报警（阶段 5 产生） */
        state_inc_alerts(app);
        feedback_post(app, FB_ALERT);
        ui_toast("晃动报警!");
        break;

    case EV_CALIB_DONE:
        ui_toast("已校准");
        feedback_post(app, FB_CLICK);
        break;

    case EV_WEB_CMD:                            /* 网页命令：ev->x = ui_cmd_t, ev->y = 参数 */
        ui_apply_command(app, (ui_cmd_t)ev->x, ev->y);
        break;

    default:
        LOGD("ui: event %d ignored", (int)ev->type);
        break;
    }
}

void *ui_thread_main(void *arg)
{
    app_t *app = (app_t *)arg;
    fbdev_t fb;
    gfx_t g;
    app_snapshot_t snap;
    app_event_t ev;
    int fps = (app->cfg.fps > 0) ? app->cfg.fps : DEFAULT_FPS;
    int frame_ms = 1000 / fps;
    uint32_t frame_count = 0;
    uint32_t fps_count = 0;
    int64_t fps_t0, last_frame_ms, next_frame_ms;

    if (frame_ms < 1) frame_ms = 1;

    pthread_setname_np(pthread_self(), "ui");

    if (fbdev_open(&fb) != 0) {
        app_thread_ready(app, TID_UI, 0, "open /dev/fb0 failed");
        return NULL;
    }
    gfx_init(&g, fb.backbuf, fb.width, fb.height, fb.r_off, fb.g_off, fb.b_off);
    state_set_device(app, DEV_FB, 1);

    memset(&g_ui, 0, sizeof(g_ui));
    g_ui.app = app;
    g_ui.page = PAGE_MONITOR;
    g_ui.theme = THEME_NIGHT;

    LOGI("ui: fb %dx%d, target %d fps", fb.width, fb.height, fps);
    app_thread_ready(app, TID_UI, 1, "fb ok");

    ui_enter_page(app, g_ui.page);

    fps_t0 = app_now_ms();
    last_frame_ms = fps_t0;
    next_frame_ms = fps_t0 + frame_ms;

    while (!app_is_stopping(app)) {
        const theme_palette_t *pal;
        float dt_s;
        int64_t now;

        /*
         * 1. 等到下一帧时刻：期间阻塞在事件队列上（来事件立刻处理，
         *    没事件就睡到 next_frame_ms）。等待时间不叠加到渲染耗时，帧率稳定。
         */
        for (;;) {
            int wait_ms;
            now = app_now_ms();
            if (now >= next_frame_ms) break;
            wait_ms = (int)(next_frame_ms - now);
            if (state_wait_event(app, &ev, wait_ms) != 0) break;
            ui_handle_event(app, &ev);
            if (app_is_stopping(app)) break;
        }
        if (app_is_stopping(app)) break;

        /* 2. 取快照（一次加锁整体值拷贝） */
        state_snapshot(app, &snap);

        /* 3. 主题解析（AUTO 且光感有效时带迟滞切换） */
        {
            theme_t nt = theme_resolve(snap.theme_mode, g_ui.theme, &snap.light,
                                       app->cfg.als_night_th, app->cfg.als_day_th);
            if (nt != g_ui.theme) {
                LOGI("ui: theme -> %s (ALS=%u)",
                     nt == THEME_DAY ? "day" : "night",
                     (unsigned)snap.light.als);
            }
            g_ui.theme = nt;
        }
        pal = theme_palette(g_ui.theme);

        /* 4. 帧间隔 dt 与当前页面逻辑 */
        now = app_now_ms();
        dt_s = (float)(now - last_frame_ms) / 1000.0f;
        if (dt_s < 0.0f) dt_s = 0.0f;
        if (dt_s > 0.2f) dt_s = 0.2f;
        last_frame_ms = now;

        switch (g_ui.page) {
        case PAGE_MONITOR: page_dashboard_tick(app, &snap, dt_s); break;
        case PAGE_BALL:    page_game_tick(app, &snap, dt_s); break;
        case PAGE_SYSTEM:  page_system_tick(app, &snap, dt_s); break;
        default: break;
        }

        /* 5. 绘制：清屏 -> 当前页 -> 顶栏 -> toast -> 提交显存 */
        gfx_clear(&g, pal->bg);
        switch (g_ui.page) {
        case PAGE_MONITOR: page_dashboard_draw(app, &snap, &g, pal); break;
        case PAGE_BALL:    page_game_draw(app, &snap, &g, pal); break;
        case PAGE_SYSTEM:  page_system_draw(app, &snap, &g, pal); break;
        default: break;
        }
        ui_draw_topbar(&snap, &g, pal, g_ui.theme);
        ui_draw_toast(&g, pal);
        fbdev_present(&fb);

        /* 6. 帧率统计与发布视图 */
        frame_count++;
        fps_count++;
        now = app_now_ms();
        if (now - fps_t0 >= 1000) {
            state_set_fps(app, (uint32_t)(fps_count * 1000 / (now - fps_t0)));
            fps_t0 = now;
            fps_count = 0;
        }
        state_set_view(app, g_ui.page, snap.theme_mode, g_ui.theme);

        /* 7. 推进下一帧时间点；渲染超时就丢弃欠账，不追帧 */
        next_frame_ms += frame_ms;
        if (next_frame_ms < now) {
            next_frame_ms = now;
        }
    }

    ui_leave_page(app, g_ui.page);
    state_set_device(app, DEV_FB, 0);
    fbdev_close(&fb);
    LOGI("ui thread exit (frames=%u)", (unsigned)frame_count);
    return NULL;
}
