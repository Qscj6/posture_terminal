#ifndef POSTURE_THEME_H
#define POSTURE_THEME_H

#include "core/types.h"

/* 昼夜两套调色板；颜色统一用 0xRRGGBB，gfx 绘制时按显存格式打包 */
typedef struct {
    uint32_t bg, bg_grid;
    uint32_t panel, panel_hi, border;
    uint32_t text, text_dim;
    uint32_t accent, accent_dim;
    uint32_t green, red, yellow, orange;
    uint32_t ball, ball_hi, wall, wall_in;
    uint32_t hole, hole_in, hazard, hazard_in, star;
} theme_palette_t;

const theme_palette_t *theme_palette(theme_t t);

/*
 * 主题解析：
 *   - 手动模式：直接返回 DAY / NIGHT
 *   - AUTO 且光感无效：保持 current（阶段 2 没有 AP3216C 时就是 NIGHT）
 *   - AUTO 且光感有效：als <= night_th 切夜间；als >= day_th 切日间；中间区间保持 current（迟滞防抖）
 */
theme_t theme_resolve(theme_mode_t mode, theme_t current, const light_sample_t *light,
                      int als_night_th, int als_day_th);

#endif /* POSTURE_THEME_H */
