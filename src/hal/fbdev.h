#ifndef POSTURE_FBDEV_H
#define POSTURE_FBDEV_H

#include <stdint.h>
#include <stddef.h>

/*
 * framebuffer 硬件抽象（/dev/fb0，1024x600 32bpp）
 * ARM 版用 src/hal/fbdev.c 真正映射显存；
 * PC 仿真版用 src/sim/fbdev_sim.c 分配内存"显存"，present 时导出 BMP。
 */
typedef struct {
    int       fd;
    uint8_t  *mmap_base;
    size_t    mmap_len;
    uint32_t  *backbuf;         /* 内存后备缓冲 width*height，gfx 直接画这里 */
    int       width, height, bpp, line_length;
    int       r_off, g_off, b_off;   /* RGB 分量在 32bpp 像素里的位偏移 */
} fbdev_t;

int  fbdev_open(fbdev_t *fb);       /* 0 成功，-1 失败（内部已打日志） */
void fbdev_close(fbdev_t *fb);
void fbdev_present(fbdev_t *fb);    /* backbuf -> 显存（仿真版：导出 BMP） */

#endif /* POSTURE_FBDEV_H */
