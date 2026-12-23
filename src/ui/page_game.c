#include "ui/page.h"
#include "app.h"
#include "core/feedback.h"

#include <stdio.h>
#include <string.h>
#include <math.h>

/*
 * BALL 页：体感滚球（原 gravity_ball.c 的五关玩法移植）
 *
 *   - 物理固定 60Hz：UI 线程 30fps，page_game_tick() 用累加器把 dt 拆成 16.67ms 物理步
 *     （原 accel_gain=1.65、阻尼 0.982、4 子步、反弹 0.55、关卡坐标全部原样保留）
 *   - 反馈：原 beep_frames/led_frames 帧计数改为 feedback_post(FB_*)
 *   - 状态机：IDLE(点击开始) -> RUNNING -> CLEAR(过关横幅) -> WIN(全部通关)
 *             离开页面自动 PAUSED，回来点击继续
 *   - 只在 UI 线程中调用，页面内部状态不需要加锁；
 *     每帧把 game_status_t 发布到快照，供顶栏 / HTTP JSON 使用
 */

#define BALL_R      18.0f
#define HOLE_R      28.0f
#define MAX_WALLS   16
#define MAX_HAZARDS 8
#define MAX_STARS   6
#define TRAIL_LEN   10

#define GAME_STEP_MS        16.6667f      /* 60Hz 物理步长 */
#define GAME_MAX_STEPS      4             /* 每帧最多补 4 步，卡顿后不追太多 */
#define CLEAR_BANNER_STEPS  55            /* 过关横幅 55 步 ≈ 0.92s（原 55 帧） */
#define WALL_BEEP_CD_STEPS  9             /* 撞墙提示音冷却 ≈ 150ms */

typedef struct { float x, y, w, h; } Rect;

typedef struct {
    float x, y;
    int collected;
} Star;

typedef struct {
    float start_x, start_y;
    float hole_x, hole_y;
    int num_walls;
    Rect walls[MAX_WALLS];
    int num_hazards;
    Rect hazards[MAX_HAZARDS];
    int num_stars;
    Star stars[MAX_STARS];
    const char *name;
} LevelDef;

typedef struct {
    int inited;
    LevelDef levels[5];
    int num_levels;
    int cur_lv;
    int score;
    game_state_t state;
    game_state_t resume_state;     /* 从 PAUSED 恢复时要回到的状态：RUNNING 或 CLEAR */

    float bx, by, vx, vy;
    float trail_x[TRAIL_LEN], trail_y[TRAIL_LEN];

    int   clear_steps;             /* 过关横幅剩余物理步数 */
    int   wall_cd_steps;           /* 撞墙提示音冷却步数 */
    int   frame;                   /* 物理步计数（洞口脉冲/尾迹用） */
    float elapsed_s;               /* 游戏计时（只在 RUNNING/CLEAR 时累加） */
    float acc_ms;                  /* 物理步累加器 */
} game_ctx_t;

static game_ctx_t g_game;

/* ==================== 关卡数据（坐标沿用原 gravity_ball.c） ==================== */

static void init_levels(game_ctx_t *gm)
{
    LevelDef *lv = gm->levels;

    /* 第 1 关：热身 */
    lv[0] = (LevelDef){
        .name = "热身",
        .start_x = 120, .start_y = 330,
        .hole_x = 900, .hole_y = 330,
        .num_walls = 2,
        .walls = {
            {420, 120, 32, 240},
            {640, 290, 32, 240},
        },
        .num_hazards = 0,
        .num_stars = 3,
        .stars = {
            {290, 200, 0},
            {530, 330, 0},
            {760, 460, 0},
        },
    };

    /* 第 2 关：蛇形走廊 */
    lv[1] = (LevelDef){
        .name = "蛇形走廊",
        .start_x = 100, .start_y = 140,
        .hole_x = 920, .hole_y = 500,
        .num_walls = 4,
        .walls = {
            {250, HUD_H + 14, 28, 370},
            {470, 210, 28, 376},
            {690, HUD_H + 14, 28, 370},
            {820, 360, 190, 26},
        },
        .num_hazards = 0,
        .num_stars = 3,
        .stars = {
            {150, 500, 0},
            {580, 150, 0},
            {760, 500, 0},
        },
    };

    /* 第 3 关：激光陷阱 */
    lv[2] = (LevelDef){
        .name = "激光陷阱",
        .start_x = 110, .start_y = 510,
        .hole_x = 910, .hole_y = 145,
        .num_walls = 3,
        .walls = {
            {300, 220, 28, 220},
            {510, 120, 28, 200},
            {720, 240, 28, 220},
        },
        .num_hazards = 3,
        .hazards = {
            {380, 440, 70, 46},
            {520, 390, 70, 46},
            {630, 120, 64, 46},
        },
        .num_stars = 3,
        .stars = {
            {200, 160, 0},
            {460, 320, 0},
            {820, 480, 0},
        },
    };

    /* 第 4 关：双门阵 */
    lv[3] = (LevelDef){
        .name = "双门阵",
        .start_x = 100, .start_y = 330,
        .hole_x = 920, .hole_y = 330,
        .num_walls = 6,
        .walls = {
            {270, HUD_H + 14, 26, 210},
            {270, 390, 26, 196},
            {510, 190, 26, 280},
            {740, HUD_H + 14, 26, 210},
            {740, 390, 26, 196},
            {380, 120, 260, 24},
        },
        .num_hazards = 2,
        .hazards = {
            {390, 490, 90, 42},
            {610, 290, 56, 70},
        },
        .num_stars = 4,
        .stars = {
            {283, 330, 0},
            {420, 220, 0},
            {630, 480, 0},
            {753, 330, 0},
        },
    };

    /* 第 5 关：终极迷宫 */
    lv[4] = (LevelDef){
        .name = "终极迷宫",
        .start_x = 90, .start_y = 130,
        .hole_x = 520, .hole_y = 335,
        .num_walls = 7,
        .walls = {
            {200, HUD_H + 14, 24, 380},
            {200, 420, 220, 24},
            {390, 200, 24, 244},
            {390, 200, 280, 24},
            {650, 200, 24, 260},
            {480, 436, 194, 24},
            {820, 140, 24, 340},
        },
        .num_hazards = 3,
        .hazards = {
            {100, 510, 72, 46},
            {480, 110, 110, 38},
            {710, 500, 86, 46},
        },
        .num_stars = 4,
        .stars = {
            {115, 360, 0},
            {300, 300, 0},
            {740, 240, 0},
            {920, 330, 0},
        },
    };
}

/* ==================== 碰撞（原 gravity_ball.c 逻辑） ==================== */

static int circle_rect_collide(float *bx, float *by, float *vx, float *vy,
                               float r, const Rect *rc)
{
    float nearest_x = *bx;
    float nearest_y = *by;
    float dx, dy, d2, dist, nx, ny, overlap, vn;

    if (nearest_x < rc->x) nearest_x = rc->x;
    if (nearest_x > rc->x + rc->w) nearest_x = rc->x + rc->w;
    if (nearest_y < rc->y) nearest_y = rc->y;
    if (nearest_y > rc->y + rc->h) nearest_y = rc->y + rc->h;

    dx = *bx - nearest_x;
    dy = *by - nearest_y;
    d2 = dx * dx + dy * dy;
    if (d2 >= r * r) return 0;

    dist = sqrtf(d2);
    if (dist > 1e-4f) {
        nx = dx / dist;
        ny = dy / dist;
    } else {
        nx = 0.0f;
        ny = -1.0f;
    }

    overlap = r - dist;
    *bx += nx * overlap;
    *by += ny * overlap;

    vn = (*vx) * nx + (*vy) * ny;
    if (vn < 0.0f) {
        const float restitution = 0.55f;
        *vx -= (1.0f + restitution) * vn * nx;
        *vy -= (1.0f + restitution) * vn * ny;
        return (vn < -1.8f) ? 1 : 0;
    }
    return 0;
}

static int circle_rect_overlap(float bx, float by, float r, const Rect *rc)
{
    float nx = bx < rc->x ? rc->x : (bx > rc->x + rc->w ? rc->x + rc->w : bx);
    float ny = by < rc->y ? rc->y : (by > rc->y + rc->h ? rc->y + rc->h : by);
    float dx = bx - nx, dy = by - ny;

    return (dx * dx + dy * dy) < (r * r * 0.75f);
}

/* ==================== 状态辅助 ==================== */

static void reset_ball(game_ctx_t *gm)
{
    const LevelDef *lv = &gm->levels[gm->cur_lv];
    int i;

    gm->bx = lv->start_x;
    gm->by = lv->start_y;
    gm->vx = 0.0f;
    gm->vy = 0.0f;
    for (i = 0; i < TRAIL_LEN; i++) {
        gm->trail_x[i] = gm->bx;
        gm->trail_y[i] = gm->by;
    }
}

static void reset_level_stars(game_ctx_t *gm, int lv_idx)
{
    LevelDef *lv = &gm->levels[lv_idx];
    int i;

    for (i = 0; i < lv->num_stars; i++) {
        lv->stars[i].collected = 0;
    }
}

static void game_reset_all(game_ctx_t *gm)
{
    int i;

    init_levels(gm);
    gm->cur_lv = 0;
    gm->score = 0;
    gm->elapsed_s = 0.0f;
    gm->clear_steps = 0;
    gm->wall_cd_steps = 0;
    gm->frame = 0;
    gm->acc_ms = 0.0f;
    gm->state = GAME_IDLE;
    gm->resume_state = GAME_RUNNING;
    for (i = 0; i < gm->num_levels; i++) {
        reset_level_stars(gm, i);
    }
    reset_ball(gm);
}

static void game_ensure_init(app_t *app)
{
    (void)app;
    if (g_game.inited) return;

    memset(&g_game, 0, sizeof(g_game));
    init_levels(&g_game);
    g_game.num_levels = 5;
    g_game.cur_lv = 0;
    g_game.score = 0;
    g_game.elapsed_s = 0.0f;
    g_game.state = GAME_IDLE;
    g_game.resume_state = GAME_RUNNING;
    reset_ball(&g_game);
    g_game.inited = 1;
}

static void game_publish(app_t *app, const game_ctx_t *gm)
{
    game_status_t st;
    const LevelDef *lv = &gm->levels[gm->cur_lv];
    int i, stars = 0;

    memset(&st, 0, sizeof(st));
    st.state = gm->state;
    st.level = gm->cur_lv;
    snprintf(st.level_name, sizeof(st.level_name), "%s", lv->name ? lv->name : "");
    st.score = gm->score;
    for (i = 0; i < lv->num_stars; i++) {
        if (lv->stars[i].collected) stars++;
    }
    st.stars = stars;
    st.time_s = (int)gm->elapsed_s;
    state_update_game(app, &st);
}

static void game_start_or_resume(app_t *app)
{
    if (g_game.state == GAME_IDLE) {
        g_game.state = GAME_RUNNING;
        g_game.acc_ms = 0.0f;
        feedback_post(app, FB_CLICK);
    } else if (g_game.state == GAME_PAUSED) {
        g_game.state = g_game.resume_state;
        g_game.acc_ms = 0.0f;
        feedback_post(app, FB_CLICK);
    } else if (g_game.state == GAME_WIN) {
        game_reset_all(&g_game);
        g_game.state = GAME_RUNNING;
        g_game.acc_ms = 0.0f;
        feedback_post(app, FB_CLICK);
    }
}

/* ==================== 物理步（固定 60Hz） ==================== */

static void game_step(app_t *app, game_ctx_t *gm, float gx, float gy)
{
    LevelDef *lv = &gm->levels[gm->cur_lv];

    gm->frame++;
    if (gm->wall_cd_steps > 0) gm->wall_cd_steps--;

    /* 过关横幅计时：结束后进入下一关或全部通关 */
    if (gm->state == GAME_CLEAR) {
        if (--gm->clear_steps <= 0) {
            gm->clear_steps = 0;
            if (gm->cur_lv + 1 < gm->num_levels) {
                gm->cur_lv++;
                reset_ball(gm);
                gm->state = GAME_RUNNING;
                feedback_post(app, FB_CLEAR);
            } else {
                gm->state = GAME_WIN;
                feedback_post(app, FB_WIN);
            }
        }
        return;
    }

    if (gm->state != GAME_RUNNING) return;

    {
        const float accel_gain = 1.65f;
        int s, i;
        int wall_hit = 0;

        gm->vx += gx * accel_gain;
        gm->vy += gy * accel_gain;
        gm->vx *= 0.982f;
        gm->vy *= 0.982f;
        if (gm->vx > 16.0f)  gm->vx = 16.0f;
        if (gm->vx < -16.0f) gm->vx = -16.0f;
        if (gm->vy > 16.0f)  gm->vy = 16.0f;
        if (gm->vy < -16.0f) gm->vy = -16.0f;

        for (s = 0; s < 4; s++) {
            float min_x, max_x, min_y, max_y;

            gm->bx += gm->vx / 4.0f;
            gm->by += gm->vy / 4.0f;

            /* 外框墙边界 */
            min_x = 14.0f + BALL_R;
            max_x = (float)APP_SCREEN_W - 14.0f - BALL_R;
            min_y = HUD_H + 14.0f + BALL_R;
            max_y = (float)APP_SCREEN_H - 14.0f - BALL_R;
            if (gm->bx < min_x) { gm->bx = min_x; if (gm->vx < -2.2f) wall_hit = 1; gm->vx = -gm->vx * 0.55f; }
            if (gm->bx > max_x) { gm->bx = max_x; if (gm->vx >  2.2f) wall_hit = 1; gm->vx = -gm->vx * 0.55f; }
            if (gm->by < min_y) { gm->by = min_y; if (gm->vy < -2.2f) wall_hit = 1; gm->vy = -gm->vy * 0.55f; }
            if (gm->by > max_y) { gm->by = max_y; if (gm->vy >  2.2f) wall_hit = 1; gm->vy = -gm->vy * 0.55f; }

            for (i = 0; i < lv->num_walls; i++) {
                if (circle_rect_collide(&gm->bx, &gm->by, &gm->vx, &gm->vy,
                                        BALL_R, &lv->walls[i])) {
                    wall_hit = 1;
                }
            }
        }

        if (wall_hit && gm->wall_cd_steps == 0) {
            feedback_post(app, FB_WALL);
            gm->wall_cd_steps = WALL_BEEP_CD_STEPS;
        }

        /* 收集星星 */
        for (i = 0; i < lv->num_stars; i++) {
            if (!lv->stars[i].collected) {
                float dx = gm->bx - lv->stars[i].x;
                float dy = gm->by - lv->stars[i].y;
                if (dx * dx + dy * dy < (BALL_R + 12.0f) * (BALL_R + 12.0f)) {
                    lv->stars[i].collected = 1;
                    gm->score += 50;
                    feedback_post(app, FB_STAR);
                }
            }
        }

        /* 碰到红色陷阱：回起点 */
        for (i = 0; i < lv->num_hazards; i++) {
            if (circle_rect_overlap(gm->bx, gm->by, BALL_R, &lv->hazards[i])) {
                int k;
                gm->bx = lv->start_x;
                gm->by = lv->start_y;
                gm->vx = 0.0f;
                gm->vy = 0.0f;
                for (k = 0; k < TRAIL_LEN; k++) {
                    gm->trail_x[k] = gm->bx;
                    gm->trail_y[k] = gm->by;
                }
                feedback_post(app, FB_TRAP);
                break;
            }
        }

        /* 判断进洞过关 */
        {
            float hdx = gm->bx - lv->hole_x;
            float hdy = gm->by - lv->hole_y;
            if (hdx * hdx + hdy * hdy < (HOLE_R - 2.0f) * (HOLE_R - 2.0f)) {
                gm->score += 100;
                feedback_post(app, FB_HOLE);
                gm->clear_steps = CLEAR_BANNER_STEPS;
                gm->state = GAME_CLEAR;
                return;
            }
        }

        /* 轨迹记录：每 2 个物理步 */
        if ((gm->frame & 1) == 0) {
            for (i = TRAIL_LEN - 1; i > 0; i--) {
                gm->trail_x[i] = gm->trail_x[i - 1];
                gm->trail_y[i] = gm->trail_y[i - 1];
            }
            gm->trail_x[0] = gm->bx;
            gm->trail_y[0] = gm->by;
        }
    }
}

/* ==================== 页面接口 ==================== */

void page_game_enter(app_t *app)
{
    game_ensure_init(app);
    game_publish(app, &g_game);
}

void page_game_leave(app_t *app)
{
    (void)app;
    if (!g_game.inited) return;
    if (g_game.state == GAME_RUNNING || g_game.state == GAME_CLEAR) {
        g_game.resume_state = g_game.state;
        g_game.state = GAME_PAUSED;
        g_game.acc_ms = 0.0f;
    }
}

void page_game_tick(app_t *app, const app_snapshot_t *snap, float dt_s)
{
    float gx = 0.0f, gy = 0.0f;
    int steps = 0;

    game_ensure_init(app);

    if (snap && snap->imu.valid) {
        gx = snap->imu.ax;
        gy = snap->imu.ay;
    }

    if (g_game.state == GAME_RUNNING || g_game.state == GAME_CLEAR) {
        g_game.elapsed_s += dt_s;
        g_game.acc_ms += dt_s * 1000.0f;

        while (g_game.acc_ms >= GAME_STEP_MS && steps < GAME_MAX_STEPS) {
            game_step(app, &g_game, gx, gy);
            g_game.acc_ms -= GAME_STEP_MS;
            steps++;
            if (g_game.state != GAME_RUNNING && g_game.state != GAME_CLEAR) break;
        }
        if (g_game.acc_ms > GAME_STEP_MS * GAME_MAX_STEPS) {
            g_game.acc_ms = 0.0f;
        }
    } else {
        g_game.acc_ms = 0.0f;
    }

    game_publish(app, &g_game);
}

void page_game_touch(app_t *app, const app_snapshot_t *snap, int x, int y)
{
    (void)snap;
    game_ensure_init(app);

    if (x < 14 || x > APP_SCREEN_W - 14 || y < HUD_H + 10 || y > APP_SCREEN_H - 10) {
        return;
    }

    if (g_game.state == GAME_IDLE || g_game.state == GAME_PAUSED ||
        g_game.state == GAME_WIN) {
        game_start_or_resume(app);
        game_publish(app, &g_game);
    }
}

void page_game_key(app_t *app)
{
    game_ensure_init(app);

    if (g_game.state == GAME_WIN) {
        /* 全部通关后：整个重开 */
        game_reset_all(&g_game);
        g_game.state = GAME_RUNNING;
        feedback_post(app, FB_CLICK);
    } else {
        /* 切到下一关并重置该关（沿用原 gravity_ball 的 KEY0 行为） */
        g_game.cur_lv = (g_game.cur_lv + 1) % g_game.num_levels;
        reset_ball(&g_game);
        reset_level_stars(&g_game, g_game.cur_lv);
        g_game.clear_steps = 0;
        g_game.wall_cd_steps = 0;
        g_game.state = GAME_RUNNING;
        g_game.acc_ms = 0.0f;
        feedback_post(app, FB_CLICK);
    }
    game_publish(app, &g_game);
}

void page_game_command(app_t *app, ui_cmd_t cmd, int arg)
{
    (void)arg;
    game_ensure_init(app);

    switch (cmd) {
    case CMD_GAME_START:
        game_start_or_resume(app);
        break;
    case CMD_GAME_RESET:
        game_reset_all(&g_game);
        feedback_post(app, FB_CLICK);
        break;
    case CMD_GAME_PAUSE:
        if (g_game.state == GAME_RUNNING || g_game.state == GAME_CLEAR) {
            g_game.resume_state = g_game.state;
            g_game.state = GAME_PAUSED;
            g_game.acc_ms = 0.0f;
        }
        break;
    default:
        break;
    }
    game_publish(app, &g_game);
}

/* ==================== 绘制 ==================== */

void page_game_draw(app_t *app, const app_snapshot_t *snap, gfx_t *g,
                    const theme_palette_t *th)
{
    const int w = g->w;
    const int h = g->h;
    LevelDef *lv;
    int i;

    (void)app;
    (void)snap;
    game_ensure_init(app);
    lv = &g_game.levels[g_game.cur_lv];

    /* 场地网格 */
    for (i = 64; i < w; i += 64) {
        gfx_fill_rect(g, i, HUD_H + 14, 1, h - HUD_H - 28, th->bg_grid);
    }
    for (i = HUD_H + 64; i < h; i += 64) {
        gfx_fill_rect(g, 14, i, w - 28, 1, th->bg_grid);
    }

    /* 场地边框 */
    gfx_rect_border(g, 10, HUD_H + 10, w - 20, h - HUD_H - 20, 4, th->wall);

    /* 目标洞（脉冲光圈） */
    {
        int pulse = (int)(4.0f * sinf(g_game.frame * 0.14f));
        int hx = (int)lv->hole_x;
        int hy = (int)lv->hole_y;

        gfx_fill_circle(g, hx, hy, (int)HOLE_R + 6 + pulse, th->hole_in);
        gfx_circle_ring(g, hx, hy, (int)HOLE_R + 6 + pulse, (int)HOLE_R + 2 + pulse, th->hole);
        gfx_fill_circle(g, hx, hy, (int)HOLE_R - 6, th->hole);
    }

    /* 墙体 */
    for (i = 0; i < lv->num_walls; i++) {
        Rect *rc = &lv->walls[i];
        gfx_fill_rect(g, (int)rc->x, (int)rc->y, (int)rc->w, (int)rc->h, th->wall_in);
        gfx_rect_border(g, (int)rc->x, (int)rc->y, (int)rc->w, (int)rc->h, 3, th->wall);
    }

    /* 陷阱 */
    for (i = 0; i < lv->num_hazards; i++) {
        Rect *rc = &lv->hazards[i];
        gfx_fill_rect(g, (int)rc->x, (int)rc->y, (int)rc->w, (int)rc->h, th->hazard_in);
        gfx_rect_border(g, (int)rc->x, (int)rc->y, (int)rc->w, (int)rc->h, 3, th->hazard);
    }

    /* 星星奖励 */
    for (i = 0; i < lv->num_stars; i++) {
        if (!lv->stars[i].collected) {
            gfx_fill_circle(g, (int)lv->stars[i].x, (int)lv->stars[i].y, 11, th->star);
            gfx_fill_circle(g, (int)lv->stars[i].x - 3, (int)lv->stars[i].y - 3, 4, th->ball_hi);
        }
    }

    /* 小球尾迹 */
    for (i = TRAIL_LEN - 1; i >= 1; i--) {
        int tr = (int)(BALL_R * (float)(TRAIL_LEN - i) / (float)(TRAIL_LEN + 2));
        if (tr > 2) {
            int k = 220 - i * 18;
            uint32_t col = ((uint32_t)(k / 2) << 16) | ((uint32_t)(k / 4) << 8) | 20u;
            gfx_fill_circle(g, (int)g_game.trail_x[i], (int)g_game.trail_y[i], tr, col);
        }
    }

    /* 小球本体 + 高光 */
    gfx_fill_circle(g, (int)g_game.bx, (int)g_game.by, (int)BALL_R, th->ball);
    gfx_fill_circle(g, (int)g_game.bx - 5, (int)g_game.by - 5, 5, th->ball_hi);

    /* 底部操作提示 */
    {
        const char *hint = "点击:开始/重开  KEY0:下一关";
        int tw = gfx_text_zh_width(hint, 1);
        gfx_text_zh(g, w - 16 - tw, h - 34, 1, th->text_dim, hint);
    }

    /* 状态覆盖层 */
    if (g_game.state == GAME_IDLE) {
        int tw = gfx_text_zh_width("点击开始", 3);
        gfx_fill_rect(g, 312, 248, 400, 104, th->panel);
        gfx_rect_border(g, 312, 248, 400, 104, 3, th->accent);
        gfx_text_zh(g, (w - tw) / 2, 276, 3, th->accent, "点击开始");
    } else if (g_game.state == GAME_PAUSED) {
        int tw = gfx_text_zh_width("已暂停", 3);
        int tw2 = gfx_text_zh_width("点击继续", 1);
        gfx_fill_rect(g, 312, 248, 400, 104, th->panel);
        gfx_rect_border(g, 312, 248, 400, 104, 3, th->accent);
        gfx_text_zh(g, (w - tw) / 2, 262, 3, th->accent, "已暂停");
        gfx_text_zh(g, (w - tw2) / 2, 316, 1, th->text_dim, "点击继续");
    } else if (g_game.state == GAME_CLEAR) {
        int tw = gfx_text_zh_width("过关!", 3);
        gfx_fill_rect(g, 290, 260, 444, 110, th->panel);
        gfx_rect_border(g, 290, 260, 444, 110, 4, th->green);
        gfx_text_zh(g, (w - tw) / 2, 290, 3, th->green, "过关!");
    } else if (g_game.state == GAME_WIN) {
        int tw = gfx_text_zh_width("全部通关!", 3);
        int tw2 = gfx_text_zh_width("点击重开 / 按KEY0重新开始", 1);
        gfx_fill_rect(g, 220, 230, 584, 160, th->panel);
        gfx_rect_border(g, 220, 230, 584, 160, 5, th->star);
        gfx_text_zh(g, (w - tw) / 2, 252, 3, th->star, "全部通关!");
        gfx_text_zh(g, (w - tw2) / 2, 330, 1, th->text, "点击重开 / 按KEY0重新开始");
    }
}
