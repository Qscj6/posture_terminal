#ifndef POSTURE_GFX_H
#define POSTURE_GFX_H

#include <stdint.h>

/*
 * 软件绘图库（不依赖任何图形库）
 *   - 画布是 fbdev 的 backbuf（32bpp），gfx_t 记录像素中 RGB 的位偏移
 *   - 对外颜色统一用 0xRRGGBB，函数入口按画布格式打包一次，逐像素时不再转换
 *   - 所有图元自动裁剪到画布范围内
 */

typedef struct {
    uint32_t *buf;
    int w, h;
    int r_off, g_off, b_off;
} gfx_t;

void gfx_init(gfx_t *g, uint32_t *buf, int w, int h, int r_off, int g_off, int b_off);
uint32_t gfx_pack(const gfx_t *g, uint32_t rgb);

void gfx_clear(gfx_t *g, uint32_t rgb);
void gfx_fill_rect(gfx_t *g, int x, int y, int w, int h, uint32_t rgb);
void gfx_rect_border(gfx_t *g, int x, int y, int w, int h, int t, uint32_t rgb);
void gfx_fill_circle(gfx_t *g, int cx, int cy, int r, uint32_t rgb);
void gfx_circle_ring(gfx_t *g, int cx, int cy, int r_out, int r_in, uint32_t rgb);
void gfx_line(gfx_t *g, int x0, int y0, int x1, int y1, int thick, uint32_t rgb);

/* 5x7 点阵字库（自动把小写转大写），返回文本结束的 x 坐标 */
int  gfx_text(gfx_t *g, int x, int y, int scale, uint32_t rgb, const char *s);
int  gfx_text_width(const char *s, int scale);
int  gfx_printf(gfx_t *g, int x, int y, int scale, uint32_t rgb, const char *fmt, ...)
    __attribute__((format(printf, 6, 7)));

/*
 * 中文 / 中英混合文本（UTF-8）：
 *   - 汉字用 16x16 点阵字库（font_zh16.c，只包含界面用到的常用字）
 *   - ASCII 字符用 5x7 字库放大 2*scale 倍绘制（高 14*scale，在 16*scale 的格子里上下居中）
 *   - 一个基本格高 16*scale：scale=1 时汉字 16px、ASCII 14px
 */
int  gfx_text_zh(gfx_t *g, int x, int y, int scale, uint32_t rgb, const char *utf8);
int  gfx_text_zh_width(const char *utf8, int scale);

#endif /* POSTURE_GFX_H */
