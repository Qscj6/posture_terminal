#ifndef POSTURE_PAGE_H
#define POSTURE_PAGE_H

#include "core/types.h"
#include "ui/gfx.h"
#include "ui/theme.h"

struct app;

/*
 * 页面接口：每个 page_*.c 实现同一组函数，由 ui.c 按当前页调度。
 *   - enter/leave : 进入/离开页面时的初始化/清理（例如离开 BALL 页自动暂停）
 *   - tick        : 每帧逻辑（只跑在 UI 线程，不需要加锁）
 *   - draw        : 绘制内容区（顶栏由 ui.c 统一画）
 *   - touch       : 内容区内的点击（屏幕坐标）
 *   - key         : KEY0（BALL 页使用；其他页由 ui.c 映射成切页）
 */

/* MONITOR 页（page_dashboard.c） */
void page_dashboard_enter(struct app *app);
void page_dashboard_leave(struct app *app);
void page_dashboard_tick(struct app *app, const app_snapshot_t *snap, float dt_s);
void page_dashboard_draw(struct app *app, const app_snapshot_t *snap, gfx_t *g,
                         const theme_palette_t *th);
void page_dashboard_touch(struct app *app, const app_snapshot_t *snap, int x, int y);

/* BALL 页（page_game.c；阶段 3 为占位，阶段 4 完整实现） */
void page_game_enter(struct app *app);
void page_game_leave(struct app *app);
void page_game_tick(struct app *app, const app_snapshot_t *snap, float dt_s);
void page_game_draw(struct app *app, const app_snapshot_t *snap, gfx_t *g,
                    const theme_palette_t *th);
void page_game_touch(struct app *app, const app_snapshot_t *snap, int x, int y);
void page_game_key(struct app *app);
void page_game_command(struct app *app, ui_cmd_t cmd, int arg);

/* SYSTEM 页（page_system.c；阶段 3 为占位，阶段 7 完整实现） */
void page_system_enter(struct app *app);
void page_system_leave(struct app *app);
void page_system_tick(struct app *app, const app_snapshot_t *snap, float dt_s);
void page_system_draw(struct app *app, const app_snapshot_t *snap, gfx_t *g,
                      const theme_palette_t *th);
void page_system_touch(struct app *app, const app_snapshot_t *snap, int x, int y);

#endif /* POSTURE_PAGE_H */
