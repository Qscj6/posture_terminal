#include "hal/fbdev.h"
#include "common/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <fcntl.h>
#include <errno.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <linux/fb.h>

/*
 * 真实 framebuffer 后端（只编进 ARM 版）
 * 沿用 gravity_ball.c 中已验证通过的 /dev/fb0 打开、ioctl、mmap 与 present 逻辑。
 */

int fbdev_open(fbdev_t *fb)
{
    struct fb_var_screeninfo vinfo;
    struct fb_fix_screeninfo finfo;

    memset(fb, 0, sizeof(*fb));
    fb->fd = -1;

    fb->fd = open("/dev/fb0", O_RDWR | O_CLOEXEC);
    if (fb->fd < 0) {
        LOGE("fbdev: open /dev/fb0 failed: %s", strerror(errno));
        return -1;
    }

    if (ioctl(fb->fd, FBIOGET_VSCREENINFO, &vinfo) < 0 ||
        ioctl(fb->fd, FBIOGET_FSCREENINFO, &finfo) < 0) {
        LOGE("fbdev: ioctl FBIOGET_* failed: %s", strerror(errno));
        goto fail;
    }

    if (vinfo.bits_per_pixel != 32) {
        LOGE("fbdev: unsupported bpp=%u (expect 32)", vinfo.bits_per_pixel);
        goto fail;
    }

    fb->width       = (int)vinfo.xres;
    fb->height      = (int)vinfo.yres;
    fb->bpp         = 32;
    fb->line_length = (int)finfo.line_length;
    fb->r_off       = (int)vinfo.red.offset;
    fb->g_off       = (int)vinfo.green.offset;
    fb->b_off       = (int)vinfo.blue.offset;
    fb->mmap_len    = finfo.smem_len;

    fb->mmap_base = (uint8_t *)mmap(NULL, fb->mmap_len, PROT_READ | PROT_WRITE,
                                    MAP_SHARED, fb->fd, 0);
    if (fb->mmap_base == MAP_FAILED) {
        fb->mmap_base = NULL;
        LOGE("fbdev: mmap failed: %s", strerror(errno));
        goto fail;
    }

    fb->backbuf = (uint32_t *)calloc((size_t)fb->width * (size_t)fb->height,
                                     sizeof(uint32_t));
    if (!fb->backbuf) {
        LOGE("fbdev: calloc backbuf failed");
        goto fail;
    }

    LOGI("fbdev: /dev/fb0 %dx%d 32bpp line=%d rgb_off=%d/%d/%d",
         fb->width, fb->height, fb->line_length, fb->r_off, fb->g_off, fb->b_off);
    return 0;

fail:
    fbdev_close(fb);
    return -1;
}

void fbdev_close(fbdev_t *fb)
{
    if (fb->backbuf) {
        free(fb->backbuf);
        fb->backbuf = NULL;
    }
    if (fb->mmap_base) {
        munmap(fb->mmap_base, fb->mmap_len);
        fb->mmap_base = NULL;
    }
    if (fb->fd >= 0) {
        close(fb->fd);
        fb->fd = -1;
    }
}

void fbdev_present(fbdev_t *fb)
{
    int row_bytes = fb->width * (fb->bpp / 8);

    if (fb->line_length == row_bytes) {
        memcpy(fb->mmap_base, fb->backbuf, (size_t)row_bytes * (size_t)fb->height);
    } else {
        int y;
        for (y = 0; y < fb->height; y++) {
            memcpy(fb->mmap_base + (size_t)y * (size_t)fb->line_length,
                   fb->backbuf + (size_t)y * (size_t)fb->width,
                   (size_t)row_bytes);
        }
    }
}
