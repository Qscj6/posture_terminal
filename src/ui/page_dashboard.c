#include "ui/page.h"
#include "app.h"

#include <stdio.h>
#include <math.h>

/*
 * MONITOR 页（中文界面）：
 *   左：姿态仪（水平仪圆盘 + 倾斜小球）+ 俯仰/横滚/模值读数
 *   右上：加速度三轴卡片
 *   右中：陀螺仪三轴卡片
 *   右下：温度卡片、AP3216C 光感卡片（阶段 5 接入后有效）
 *   最下：128 点加速度波形（X 橙 / Y 绿 / Z 蓝）
 *
 * 中文字库只包含 tools/font_chars.txt 里的常用字，缺字会画成方框；
 * 新增界面文字时把新汉字加进 font_chars.txt 后重新运行 gen_font_zh16.ps1 即可。
 */

#define WAVE_RANGE_MG 1000

static void card_frame(gfx_t *g, const theme_palette_t *th, int x, int y, int w, int h)
{
    gfx_fill_rect(g, x, y, w, h, th->panel);
    gfx_rect_border(g, x, y, w, h, 2, th->border);
}

static const hist_sample_t *hist_at(const app_snapshot_t *snap, int i)
{
    int oldest = (snap->hist_head - snap->hist_count + IMU_HIST_LEN) % IMU_HIST_LEN;
    return &snap->hist[(oldest + i) % IMU_HIST_LEN];
}

static void draw_wave_axis(gfx_t *g, const app_snapshot_t *snap, int which,
                           int x0, int x1, int yc, int half_h, uint32_t col)
{
    int i;
    int have = 0;
    int prev_x = 0, prev_y = 0;
    int n = snap->hist_count;

    if (n > IMU_HIST_LEN) n = IMU_HIST_LEN;

    for (i = 0; i < n; i++) {
        const hist_sample_t *hs = hist_at(snap, i);
        int mg = (which == 0) ? hs->x_mg : ((which == 1) ? hs->y_mg : hs->z_mg);
        int px, py;

        if (mg > WAVE_RANGE_MG)  mg = WAVE_RANGE_MG;
        if (mg < -WAVE_RANGE_MG) mg = -WAVE_RANGE_MG;

        px = x0 + (i * (x1 - x0)) / (IMU_HIST_LEN - 1);
        py = yc - (mg * half_h) / WAVE_RANGE_MG;

        if (have) {
            gfx_line(g, prev_x, prev_y, px, py, 2, col);
        }
        prev_x = px;
        prev_y = py;
        have = 1;
    }
}

void page_dashboard_enter(app_t *app)
{
    (void)app;
}

void page_dashboard_leave(app_t *app)
{
    (void)app;
}

void page_dashboard_tick(app_t *app, const app_snapshot_t *snap, float dt_s)
{
    (void)app;
    (void)snap;
    (void)dt_s;
}

void page_dashboard_touch(app_t *app, const app_snapshot_t *snap, int x, int y)
{
    (void)app;
    (void)snap;
    (void)x;
    (void)y;
}

void page_dashboard_draw(app_t *app, const app_snapshot_t *snap, gfx_t *g,
                         const theme_palette_t *th)
{
    const imu_sample_t *s = &snap->imu;
    char buf[128];
    int i;

    (void)app;

    /* ==================== 左：姿态面板 ==================== */
    {
        const int px = 16, py = 74, pw = 400, ph = 510;
        const int cx = px + pw / 2;        /* 216 */
        const int cy = py + 198;           /* 272 */
        const int R = 128;

        card_frame(g, th, px, py, pw, ph);
        gfx_text_zh(g, px + 16, py + 12, 2, th->accent, "姿态仪");

        gfx_circle_ring(g, cx, cy, R, R - 4, th->accent_dim);
        gfx_circle_ring(g, cx, cy, 112, 110, th->border);
        gfx_circle_ring(g, cx, cy, 60, 58, th->border);
        gfx_line(g, cx - 116, cy, cx + 116, cy, 2, th->border);
        gfx_line(g, cx, cy - 116, cx, cy + 116, 2, th->border);

        if (s->valid) {
            float vx = s->ax * 110.0f;
            float vy = s->ay * 110.0f;
            float d = sqrtf(vx * vx + vy * vy);
            int bx, by;

            if (d > 96.0f) {
                vx = vx / d * 96.0f;
                vy = vy / d * 96.0f;
            }
            bx = cx + (int)vx;
            by = cy + (int)vy;

            gfx_line(g, cx, cy, bx, by, 2, th->accent_dim);
            gfx_fill_circle(g, bx, by, 16, th->ball);
            gfx_fill_circle(g, bx - 5, by - 5, 5, th->ball_hi);
        } else {
            const char *msg = "无IMU数据";
            gfx_text_zh(g, cx - gfx_text_zh_width(msg, 1) / 2, cy - 8, 1,
                        th->text_dim, msg);
        }

        gfx_text_zh(g, px + 16, 424, 1, th->text_dim, "俯仰");
        if (s->valid) {
            int tx = gfx_printf(g, px + 150, 418, 3, th->text, "%+.1f", s->pitch_deg);
            gfx_text_zh(g, tx + 4, 424, 1, th->text_dim, "度");
        } else {
            gfx_text(g, px + 150, 418, 3, th->text_dim, "---");
        }

        gfx_text_zh(g, px + 16, 464, 1, th->text_dim, "横滚");
        if (s->valid) {
            int tx = gfx_printf(g, px + 150, 458, 3, th->text, "%+.1f", s->roll_deg);
            gfx_text_zh(g, tx + 4, 464, 1, th->text_dim, "度");
        } else {
            gfx_text(g, px + 150, 458, 3, th->text_dim, "---");
        }

        if (s->valid) {
            snprintf(buf, sizeof(buf), "模值:%.2fG  序号:%u",
                     s->mag, (unsigned)s->seq);
            gfx_text_zh(g, px + 16, 508, 1, th->text_dim, buf);
        } else {
            gfx_text_zh(g, px + 16, 508, 1, th->text_dim, "模值:--");
        }
        gfx_text_zh(g, px + 16, 542, 1, th->text_dim, "六轴传感器 50HZ");
    }

    /* ==================== 右上：加速度计 ==================== */
    {
        static const char *lbl[3] = { "X轴", "Y轴", "Z轴" };
        float v[3];

        card_frame(g, th, 432, 74, 576, 140);
        gfx_text_zh(g, 446, 84, 1, th->accent, "加速度 (G)");

        v[0] = s->ax;
        v[1] = s->ay;
        v[2] = s->az;
        for (i = 0; i < 3; i++) {
            int colx = 446 + i * 184;
            gfx_text_zh(g, colx, 116, 1, th->text_dim, lbl[i]);
            if (s->valid) gfx_printf(g, colx, 138, 3, th->text, "%+.2f", v[i]);
            else          gfx_text(g, colx, 138, 3, th->text_dim, "--");
        }
    }

    /* ==================== 右中：陀螺仪 ==================== */
    {
        static const char *lbl[3] = { "X轴", "Y轴", "Z轴" };
        float v[3];

        card_frame(g, th, 432, 226, 576, 116);
        gfx_text_zh(g, 446, 236, 1, th->accent, "陀螺仪 (度/秒)");

        v[0] = s->gx;
        v[1] = s->gy;
        v[2] = s->gz;
        for (i = 0; i < 3; i++) {
            int colx = 446 + i * 184;
            gfx_text_zh(g, colx, 266, 1, th->text_dim, lbl[i]);
            if (s->valid) gfx_printf(g, colx, 288, 3, th->text, "%+6.1f", v[i]);
            else          gfx_text(g, colx, 288, 3, th->text_dim, "--");
        }
    }

    /* ==================== 温度卡 ==================== */
    card_frame(g, th, 432, 354, 280, 108);
    gfx_text_zh(g, 446, 364, 1, th->accent, "温度");
    if (s->valid) gfx_printf(g, 446, 392, 4, th->orange, "%.1fC", s->temp_c);
    else          gfx_text(g, 446, 392, 4, th->text_dim, "--.-C");
    gfx_text_zh(g, 446, 436, 1, th->text_dim, "六轴传感器");

    /* ==================== 光感卡 ==================== */
    card_frame(g, th, 724, 354, 284, 108);
    gfx_text_zh(g, 738, 364, 1, th->accent, "光感 AP3216C");
    if (snap->light.valid) {
        snprintf(buf, sizeof(buf), "红外:%u  光照:%u",
                 (unsigned)snap->light.ir, (unsigned)snap->light.als);
        gfx_text_zh(g, 738, 390, 1, th->text, buf);

        snprintf(buf, sizeof(buf), "接近:%u  %s", (unsigned)snap->light.ps,
                 (snap->theme == THEME_DAY) ? "日间" : "夜间");
        gfx_text_zh(g, 738, 416, 1, th->text, buf);
    } else {
        gfx_text_zh(g, 738, 396, 1, th->text_dim, "未接光感");
    }

    /* ==================== 右下：加速度波形 ==================== */
    {
        const int x0 = 446, x1 = 994, y0 = 502, y1 = 574;
        const int yc = (y0 + y1) / 2;

        card_frame(g, th, 432, 474, 576, 110);
        gfx_text_zh(g, 446, 480, 1, th->accent, "加速度波形 X/Y/Z");
        gfx_fill_rect(g, 900, 482, 10, 10, th->orange);
        gfx_fill_rect(g, 930, 482, 10, 10, th->green);
        gfx_fill_rect(g, 960, 482, 10, 10, th->accent);

        gfx_rect_border(g, x0, y0, x1 - x0, y1 - y0, 1, th->border);
        gfx_fill_rect(g, x0 + 1, yc, x1 - x0 - 2, 1, th->border);

        if (snap->hist_count >= 2) {
            draw_wave_axis(g, snap, 0, x0 + 2, x1 - 3, yc, 30, th->orange);
            draw_wave_axis(g, snap, 1, x0 + 2, x1 - 3, yc, 30, th->green);
            draw_wave_axis(g, snap, 2, x0 + 2, x1 - 3, yc, 30, th->accent);
        } else {
            gfx_text_zh(g, x0 + 8, yc - 8, 1, th->text_dim, "等待传感器数据...");
        }
    }
}
