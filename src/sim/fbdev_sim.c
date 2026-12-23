#include "hal/fbdev.h"
#include "common/log.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

/*
 * PC 仿真后端（只编进 make host 版本）
 *
 *   - 固定 1024x600 32bpp XRGB8888 的内存"显存"
 *   - fbdev_present() 把当前帧写成 24bpp BMP：
 *       第 1 帧写一次，之后每 15 帧覆盖一次（30fps 时约每 0.5 秒）
 *   - 输出路径默认 ./sim_frame.bmp，可用环境变量 POSTURE_SIM_BMP 覆盖
 */

static int  g_frame;
static int  g_bmp_warned;
static char g_bmp_path[256] = "sim_frame.bmp";

static void write_bmp(const fbdev_t *fb)
{
    int w = fb->width;
    int h = fb->height;
    int row = (w * 3 + 3) & ~3;
    uint32_t img_size = (uint32_t)row * (uint32_t)h;
    uint8_t hdr[54];
    uint32_t v32;
    uint16_t v16;
    int32_t  s32;
    FILE *fp;
    uint8_t *tmp;
    int x, y;

    memset(hdr, 0, sizeof(hdr));
    hdr[0] = 'B';
    hdr[1] = 'M';
    v32 = 54 + img_size; memcpy(hdr + 2,  &v32, 4);
    v32 = 54;            memcpy(hdr + 10, &v32, 4);
    v32 = 40;            memcpy(hdr + 14, &v32, 4);
    s32 = w;             memcpy(hdr + 18, &s32, 4);
    s32 = h;             memcpy(hdr + 22, &s32, 4);
    v16 = 1;             memcpy(hdr + 26, &v16, 2);
    v16 = 24;            memcpy(hdr + 28, &v16, 2);
    v32 = img_size;      memcpy(hdr + 34, &v32, 4);

    fp = fopen(g_bmp_path, "wb");
    if (!fp) {
        if (!g_bmp_warned) {
            LOGW("sim fbdev: cannot write %s", g_bmp_path);
            g_bmp_warned = 1;
        }
        return;
    }
    fwrite(hdr, 1, sizeof(hdr), fp);

    tmp = (uint8_t *)malloc((size_t)row);
    if (!tmp) {
        fclose(fp);
        return;
    }

    for (y = h - 1; y >= 0; y--) {          /* BMP 行序自下而上 */
        const uint32_t *src = fb->backbuf + (size_t)y * (size_t)w;
        for (x = 0; x < w; x++) {
            uint32_t p = src[x];
            tmp[x * 3 + 0] = (uint8_t)((p >> fb->b_off) & 0xffu);  /* B */
            tmp[x * 3 + 1] = (uint8_t)((p >> fb->g_off) & 0xffu);  /* G */
            tmp[x * 3 + 2] = (uint8_t)((p >> fb->r_off) & 0xffu);  /* R */
        }
        fwrite(tmp, 1, (size_t)row, fp);
    }

    free(tmp);
    fclose(fp);
}

int fbdev_open(fbdev_t *fb)
{
    const char *env;

    memset(fb, 0, sizeof(*fb));
    fb->fd          = -1;
    fb->width       = 1024;
    fb->height      = 600;
    fb->bpp         = 32;
    fb->line_length = fb->width * 4;
    fb->r_off       = 16;
    fb->g_off       = 8;
    fb->b_off       = 0;
    fb->backbuf     = (uint32_t *)calloc((size_t)fb->width * (size_t)fb->height,
                                         sizeof(uint32_t));
    if (!fb->backbuf) {
        LOGE("sim fbdev: calloc failed");
        return -1;
    }

    env = getenv("POSTURE_SIM_BMP");
    if (env && *env) {
        snprintf(g_bmp_path, sizeof(g_bmp_path), "%s", env);
    }
    g_frame = 0;
    g_bmp_warned = 0;

    LOGI("sim fbdev: 1024x600 32bpp (XRGB8888), bmp -> %s", g_bmp_path);
    return 0;
}

void fbdev_close(fbdev_t *fb)
{
    if (fb->backbuf) {
        free(fb->backbuf);
        fb->backbuf = NULL;
    }
    LOGI("sim fbdev: closed after %d frames", g_frame);
}

void fbdev_present(fbdev_t *fb)
{
    g_frame++;
    if (g_frame == 1 || (g_frame % 15) == 0) {
        write_bmp(fb);
        if (g_frame == 1) {
            LOGI("sim fbdev: wrote %s", g_bmp_path);
        }
    }
}
