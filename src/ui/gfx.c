#include "ui/gfx.h"
#include "ui/font_zh16.h"

#include <stdio.h>
#include <stdarg.h>
#include <string.h>

/* 5x7 ASCII 点阵字库：每字符 5 列，每列的低 7 位对应 7 行，bit0 在最上面 */
typedef struct {
    char ch;
    uint8_t cols[5];
} glyph5x7_t;

static const glyph5x7_t FONT5X7[] = {
    {' ', {0x00,0x00,0x00,0x00,0x00}},
    {':', {0x00,0x36,0x36,0x00,0x00}},
    {'/', {0x20,0x10,0x08,0x04,0x02}},
    {'-', {0x08,0x08,0x08,0x08,0x08}},
    {'+', {0x08,0x08,0x3E,0x08,0x08}},
    {'.', {0x00,0x60,0x60,0x00,0x00}},
    {'!', {0x00,0x00,0x5F,0x00,0x00}},
    {',', {0x00,0x00,0x50,0x30,0x00}},
    {'?', {0x02,0x01,0x51,0x09,0x06}},
    {'(', {0x00,0x1C,0x22,0x41,0x00}},
    {')', {0x00,0x41,0x22,0x1C,0x00}},
    {'[', {0x00,0x7F,0x41,0x41,0x00}},
    {']', {0x00,0x41,0x41,0x7F,0x00}},
    {'_', {0x40,0x40,0x40,0x40,0x40}},
    {'=', {0x14,0x14,0x14,0x14,0x14}},
    {'%', {0x23,0x13,0x08,0x64,0x62}},
    {'0', {0x3E,0x51,0x49,0x45,0x3E}},
    {'1', {0x00,0x42,0x7F,0x40,0x00}},
    {'2', {0x42,0x61,0x51,0x49,0x46}},
    {'3', {0x21,0x41,0x45,0x4B,0x31}},
    {'4', {0x18,0x14,0x12,0x7F,0x10}},
    {'5', {0x27,0x45,0x45,0x45,0x39}},
    {'6', {0x3C,0x4A,0x49,0x49,0x30}},
    {'7', {0x01,0x71,0x09,0x05,0x03}},
    {'8', {0x36,0x49,0x49,0x49,0x36}},
    {'9', {0x06,0x49,0x49,0x29,0x1E}},
    {'A', {0x7E,0x11,0x11,0x11,0x7E}},
    {'B', {0x7F,0x49,0x49,0x49,0x36}},
    {'C', {0x3E,0x41,0x41,0x41,0x22}},
    {'D', {0x7F,0x41,0x41,0x22,0x1C}},
    {'E', {0x7F,0x49,0x49,0x49,0x41}},
    {'F', {0x7F,0x09,0x09,0x09,0x01}},
    {'G', {0x3E,0x41,0x49,0x49,0x7A}},
    {'H', {0x7F,0x08,0x08,0x08,0x7F}},
    {'I', {0x00,0x41,0x7F,0x41,0x00}},
    {'J', {0x20,0x40,0x41,0x3F,0x01}},
    {'K', {0x7F,0x08,0x14,0x22,0x41}},
    {'L', {0x7F,0x40,0x40,0x40,0x40}},
    {'M', {0x7F,0x02,0x0C,0x02,0x7F}},
    {'N', {0x7F,0x04,0x08,0x10,0x7F}},
    {'O', {0x3E,0x41,0x41,0x41,0x3E}},
    {'P', {0x7F,0x09,0x09,0x09,0x06}},
    {'Q', {0x3E,0x41,0x51,0x21,0x5E}},
    {'R', {0x7F,0x09,0x19,0x29,0x46}},
    {'S', {0x46,0x49,0x49,0x49,0x31}},
    {'T', {0x01,0x01,0x7F,0x01,0x01}},
    {'U', {0x3F,0x40,0x40,0x40,0x3F}},
    {'V', {0x1F,0x20,0x40,0x20,0x1F}},
    {'W', {0x3F,0x40,0x38,0x40,0x3F}},
    {'X', {0x63,0x14,0x08,0x14,0x63}},
    {'Y', {0x07,0x08,0x70,0x08,0x07}},
    {'Z', {0x61,0x51,0x49,0x45,0x43}},
};

static const uint8_t *find_glyph(char c)
{
    size_t i;

    if (c >= 'a' && c <= 'z') c = (char)(c - 'a' + 'A');
    for (i = 0; i < sizeof(FONT5X7) / sizeof(FONT5X7[0]); i++) {
        if (FONT5X7[i].ch == c) return FONT5X7[i].cols;
    }
    return FONT5X7[0].cols;
}

void gfx_init(gfx_t *g, uint32_t *buf, int w, int h, int r_off, int g_off, int b_off)
{
    g->buf   = buf;
    g->w     = w;
    g->h     = h;
    g->r_off = r_off;
    g->g_off = g_off;
    g->b_off = b_off;
}

uint32_t gfx_pack(const gfx_t *g, uint32_t rgb)
{
    return ((((rgb >> 16) & 0xffu) << g->r_off) |
            (((rgb >> 8)  & 0xffu) << g->g_off) |
            ((rgb         & 0xffu) << g->b_off));
}

static inline void put_px(gfx_t *g, int x, int y, uint32_t col)
{
    if ((unsigned)x < (unsigned)g->w && (unsigned)y < (unsigned)g->h) {
        g->buf[(size_t)y * (size_t)g->w + (size_t)x] = col;
    }
}

static void fill_rect_p(gfx_t *g, int x, int y, int w, int h, uint32_t col)
{
    int x0 = x < 0 ? 0 : x;
    int y0 = y < 0 ? 0 : y;
    int x1 = x + w > g->w ? g->w : x + w;
    int y1 = y + h > g->h ? g->h : y + h;
    int py, px;

    for (py = y0; py < y1; py++) {
        uint32_t *row = g->buf + (size_t)py * (size_t)g->w;
        for (px = x0; px < x1; px++) {
            row[px] = col;
        }
    }
}

void gfx_clear(gfx_t *g, uint32_t rgb)
{
    uint32_t col = gfx_pack(g, rgb);
    size_t n = (size_t)g->w * (size_t)g->h;
    size_t i;

    for (i = 0; i < n; i++) {
        g->buf[i] = col;
    }
}

void gfx_fill_rect(gfx_t *g, int x, int y, int w, int h, uint32_t rgb)
{
    fill_rect_p(g, x, y, w, h, gfx_pack(g, rgb));
}

void gfx_rect_border(gfx_t *g, int x, int y, int w, int h, int t, uint32_t rgb)
{
    uint32_t col = gfx_pack(g, rgb);

    fill_rect_p(g, x, y, w, t, col);
    fill_rect_p(g, x, y + h - t, w, t, col);
    fill_rect_p(g, x, y, t, h, col);
    fill_rect_p(g, x + w - t, y, t, h, col);
}

void gfx_fill_circle(gfx_t *g, int cx, int cy, int r, uint32_t rgb)
{
    uint32_t col = gfx_pack(g, rgb);
    int dy, dx, r2;

    if (r <= 0) return;
    r2 = r * r;

    for (dy = -r; dy <= r; dy++) {
        int py = cy + dy;
        uint32_t *row;
        if ((unsigned)py >= (unsigned)g->h) continue;
        row = g->buf + (size_t)py * (size_t)g->w;
        for (dx = -r; dx <= r; dx++) {
            if (dx * dx + dy * dy <= r2) {
                int px = cx + dx;
                if ((unsigned)px < (unsigned)g->w) row[px] = col;
            }
        }
    }
}

void gfx_circle_ring(gfx_t *g, int cx, int cy, int r_out, int r_in, uint32_t rgb)
{
    uint32_t col = gfx_pack(g, rgb);
    int dy, dx, ro2, ri2;

    if (r_out <= 0) return;
    ro2 = r_out * r_out;
    ri2 = r_in * r_in;

    for (dy = -r_out; dy <= r_out; dy++) {
        int py = cy + dy;
        uint32_t *row;
        if ((unsigned)py >= (unsigned)g->h) continue;
        row = g->buf + (size_t)py * (size_t)g->w;
        for (dx = -r_out; dx <= r_out; dx++) {
            int d2 = dx * dx + dy * dy;
            if (d2 <= ro2 && d2 >= ri2) {
                int px = cx + dx;
                if ((unsigned)px < (unsigned)g->w) row[px] = col;
            }
        }
    }
}

void gfx_line(gfx_t *g, int x0, int y0, int x1, int y1, int thick, uint32_t rgb)
{
    uint32_t col = gfx_pack(g, rgb);
    int dx = x1 - x0;
    int dy = y1 - y0;
    int sx, sy, err;

    if (dx < 0) dx = -dx;
    if (dy < 0) dy = -dy;
    dy = -dy;
    sx = (x0 < x1) ? 1 : -1;
    sy = (y0 < y1) ? 1 : -1;
    err = dx + dy;

    if (thick < 1) thick = 1;

    for (;;) {
        if (thick == 1) {
            put_px(g, x0, y0, col);
        } else {
            fill_rect_p(g, x0 - thick / 2, y0 - thick / 2, thick, thick, col);
        }
        if (x0 == x1 && y0 == y1) break;
        {
            int e2 = 2 * err;
            if (e2 >= dy) { err += dy; x0 += sx; }
            if (e2 <= dx) { err += dx; y0 += sy; }
        }
    }
}

int gfx_text(gfx_t *g, int x, int y, int scale, uint32_t rgb, const char *s)
{
    uint32_t col = gfx_pack(g, rgb);
    int cx = x;

    if (scale < 1) scale = 1;

    while (*s) {
        const uint8_t *gl = find_glyph(*s++);
        int ci, ri;
        for (ci = 0; ci < 5; ci++) {
            uint8_t bits = gl[ci];
            for (ri = 0; ri < 7; ri++) {
                if (bits & (1u << ri)) {
                    fill_rect_p(g, cx + ci * scale, y + ri * scale, scale, scale, col);
                }
            }
        }
        cx += 6 * scale;
    }
    return cx;
}

int gfx_text_width(const char *s, int scale)
{
    int n = (int)strlen(s);

    if (n <= 0) return 0;
    if (scale < 1) scale = 1;
    return n * 6 * scale - scale;   /* 去掉最后一个字符右侧的 1 列间距 */
}

int gfx_printf(gfx_t *g, int x, int y, int scale, uint32_t rgb, const char *fmt, ...)
{
    char buf[128];
    va_list ap;

    va_start(ap, fmt);
    vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);

    return gfx_text(g, x, y, scale, rgb, buf);
}

/* ======================== 中文 / 中英混合文本 ======================== */

static uint32_t utf8_decode(const unsigned char **pp)
{
    const unsigned char *p = *pp;
    uint32_t cp;

    if (p[0] < 0x80) {
        *pp = p + 1;
        return (uint32_t)p[0];
    }
    if ((p[0] & 0xE0) == 0xC0 && (p[1] & 0xC0) == 0x80) {
        cp = ((uint32_t)(p[0] & 0x1F) << 6) | (uint32_t)(p[1] & 0x3F);
        *pp = p + 2;
        return cp;
    }
    if ((p[0] & 0xF0) == 0xE0 && (p[1] & 0xC0) == 0x80 && (p[2] & 0xC0) == 0x80) {
        cp = ((uint32_t)(p[0] & 0x0F) << 12) |
             ((uint32_t)(p[1] & 0x3F) << 6) |
             (uint32_t)(p[2] & 0x3F);
        *pp = p + 3;
        return cp;
    }
    *pp = p + 1;
    return '?';
}

/* 在 16*scale 高的格子里画一个 ASCII 字符（5x7 放大 2*scale 倍，上下各留 scale 像素） */
static void draw_ascii_in_zh(gfx_t *g, int x, int y, int scale, uint32_t col, char c)
{
    const uint8_t *gl = find_glyph(c);
    int s2 = scale * 2;
    int ci, ri;

    for (ci = 0; ci < 5; ci++) {
        uint8_t bits = gl[ci];
        for (ri = 0; ri < 7; ri++) {
            if (bits & (1u << ri)) {
                fill_rect_p(g, x + ci * s2, y + scale + ri * s2, s2, s2, col);
            }
        }
    }
}

static void draw_missing_glyph(gfx_t *g, int x, int y, int scale, uint32_t col)
{
    fill_rect_p(g, x, y, 16 * scale, scale, col);
    fill_rect_p(g, x, y + 15 * scale, 16 * scale, scale, col);
    fill_rect_p(g, x, y, scale, 16 * scale, col);
    fill_rect_p(g, x + 15 * scale, y, scale, 16 * scale, col);
}

int gfx_text_zh(gfx_t *g, int x, int y, int scale, uint32_t rgb, const char *utf8)
{
    uint32_t col = gfx_pack(g, rgb);
    const unsigned char *p = (const unsigned char *)utf8;
    int cx = x;

    if (scale < 1) scale = 1;

    while (*p) {
        uint32_t cp = utf8_decode(&p);

        if (cp < 0x80) {
            draw_ascii_in_zh(g, cx, y, scale, col, (char)cp);
            cx += 12 * scale;
        } else {
            const uint16_t *rows = font_zh16_find(cp);
            if (rows) {
                int r, c;
                for (r = 0; r < 16; r++) {
                    uint16_t bits = rows[r];
                    if (!bits) continue;
                    for (c = 0; c < 16; c++) {
                        if (bits & (1u << (15 - c))) {
                            fill_rect_p(g, cx + c * scale, y + r * scale, scale, scale, col);
                        }
                    }
                }
            } else {
                draw_missing_glyph(g, cx, y, scale, col);
            }
            cx += 16 * scale;
        }
    }
    return cx;
}

int gfx_text_zh_width(const char *utf8, int scale)
{
    const unsigned char *p = (const unsigned char *)utf8;
    int w = 0;
    int n = 0;

    if (scale < 1) scale = 1;
    while (*p) {
        uint32_t cp = utf8_decode(&p);
        w += (cp < 0x80) ? 12 * scale : 16 * scale;
        n++;
    }
    if (n > 0 && w >= 2 * scale) w -= 2 * scale;   /* 去掉末尾字符右侧的空隙 */
    return w;
}
