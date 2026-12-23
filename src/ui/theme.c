#include "ui/theme.h"

/* 夜间（默认，沿用 gravity_ball 的深色配色） */
static const theme_palette_t PAL_NIGHT = {
    .bg         = 0x0C1220,
    .bg_grid    = 0x162137,
    .panel      = 0x141C30,
    .panel_hi   = 0x1E2B48,
    .border     = 0x24406B,
    .text       = 0xF1F5F9,
    .text_dim   = 0x94A3B8,
    .accent     = 0x38BDF8,
    .accent_dim = 0x185A8C,
    .green      = 0x4ADE80,
    .red        = 0xEF4444,
    .yellow     = 0xFACC15,
    .orange     = 0xF97316,
    .ball       = 0xF97316,
    .ball_hi    = 0xFFEDD5,
    .wall       = 0x38BDF8,
    .wall_in    = 0x185A8C,
    .hole       = 0x10B981,
    .hole_in    = 0x064E3B,
    .hazard     = 0xEF4444,
    .hazard_in  = 0x991B1B,
    .star       = 0xFACC15,
};

/* 日间（明亮背景 + 深色文字） */
static const theme_palette_t PAL_DAY = {
    .bg         = 0xF1F5F9,
    .bg_grid    = 0xE2E8F0,
    .panel      = 0xFFFFFF,
    .panel_hi   = 0xF8FAFC,
    .border     = 0xCBD5E1,
    .text       = 0x0F172A,
    .text_dim   = 0x64748B,
    .accent     = 0x0284C7,
    .accent_dim = 0x7DD3FC,
    .green      = 0x16A34A,
    .red        = 0xDC2626,
    .yellow     = 0xCA8A04,
    .orange     = 0xEA580C,
    .ball       = 0xEA580C,
    .ball_hi    = 0xFFF7ED,
    .wall       = 0x0284C7,
    .wall_in    = 0xBAE6FD,
    .hole       = 0x059669,
    .hole_in    = 0xA7F3D0,
    .hazard     = 0xDC2626,
    .hazard_in  = 0xFECACA,
    .star       = 0xEAB308,
};

const theme_palette_t *theme_palette(theme_t t)
{
    return (t == THEME_DAY) ? &PAL_DAY : &PAL_NIGHT;
}

theme_t theme_resolve(theme_mode_t mode, theme_t current, const light_sample_t *light,
                      int als_night_th, int als_day_th)
{
    if (mode == THEME_MODE_DAY)   return THEME_DAY;
    if (mode == THEME_MODE_NIGHT) return THEME_NIGHT;
    if (!light || !light->valid)  return current;

    if ((int)light->als <= als_night_th) return THEME_NIGHT;
    if ((int)light->als >= als_day_th)   return THEME_DAY;
    return current;
}
