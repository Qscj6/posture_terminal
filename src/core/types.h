#ifndef POSTURE_TYPES_H
#define POSTURE_TYPES_H

#include <stdint.h>
#include <stddef.h>

#define APP_NAME            "posture_terminal"
#define APP_VERSION         "1.0.0"

#define HUD_H               58      /* 顶栏高度，沿用原 gravity_ball 的 HUD_H */
#define DEFAULT_FPS         30
#define DEFAULT_HTTP_PORT   8080

#define IMU_HIST_LEN        128     /* 波形环形缓冲点数：50Hz 下约 2.56s */
#define EVENT_QUEUE_CAP     32
#define TOUCH_NAME_LEN      32

/* 屏幕尺寸（固定布局 1024x600） */
#define APP_SCREEN_W        1024
#define APP_SCREEN_H        600

/* 顶栏页签布局：ui.c 绘制/命中和 sim 输入模拟共用 */
#define UI_TAB_W            112
#define UI_TAB_H            40
#define UI_TAB_Y            9
#define UI_TAB_GAP          4
#define UI_TAB_X0           664
#define UI_TAB_X(i)         (UI_TAB_X0 + (i) * (UI_TAB_W + UI_TAB_GAP))

/* SYSTEM 页底部三个自测按钮布局：page_system.c 绘制/命中和 sim 输入共用 */
#define SYS_BTN_Y           440
#define SYS_BTN_W           300
#define SYS_BTN_H           84
#define SYS_BTN_GAP         46
#define SYS_BTN_X0          16
#define SYS_BTN_X(i)        (SYS_BTN_X0 + (i) * (SYS_BTN_W + SYS_BTN_GAP))

/* ======================== 采样数据 ======================== */

typedef struct {
    uint32_t seq;
    int64_t  ts_ms;
    float ax, ay, az;       /* g：已零点校准 + 轴映射（滚球与仪表盘共用） */
    float gx, gy, gz;       /* deg/s */
    float temp_c;
    float roll_deg, pitch_deg;
    float mag;              /* sqrt(ax^2 + ay^2 + az^2) */
    int   valid;
} imu_sample_t;

typedef struct {
    uint32_t seq;
    int64_t  ts_ms;
    uint16_t ir, als, ps;   /* AP3216C 原始计数 */
    int   valid;
} light_sample_t;

typedef struct {
    int16_t x_mg, y_mg, z_mg;   /* 毫重力，供波形绘制与 JSON 历史使用 */
} hist_sample_t;

/* ======================== 页面 / 主题 / 游戏 ======================== */

typedef enum {
    PAGE_MONITOR = 0,
    PAGE_BALL,
    PAGE_SYSTEM,
    PAGE_COUNT
} page_id_t;

typedef enum {
    THEME_MODE_AUTO = 0,
    THEME_MODE_DAY,
    THEME_MODE_NIGHT
} theme_mode_t;

typedef enum {
    THEME_DAY = 0,
    THEME_NIGHT
} theme_t;

typedef enum {
    GAME_IDLE = 0,
    GAME_RUNNING,
    GAME_CLEAR,
    GAME_WIN,
    GAME_PAUSED
} game_state_t;

typedef struct {
    game_state_t state;
    int  level;                 /* 0..4 */
    char level_name[16];
    int  score;
    int  stars;
    int  time_s;
} game_status_t;

/* ======================== 设备 / 线程编号 ======================== */

typedef enum {
    DEV_FB = 0,
    DEV_ICM20608,
    DEV_AP3216C,
    DEV_BEEP,
    DEV_GPIOLED,
    DEV_KEY0,
    DEV_TOUCH,
    DEV_HTTP,
    DEV_COUNT
} dev_id_t;

typedef enum {
    TID_SENSOR = 0,
    TID_INPUT,
    TID_UI,
    TID_FEEDBACK,
    TID_HTTP,
    TID_COUNT
} thread_id_t;

/* ======================== 命令 / 事件 / 反馈模式 ======================== */

typedef enum {
    CMD_NONE = 0,
    CMD_PAGE_NEXT,
    CMD_PAGE_SET,       /* arg = page_id_t */
    CMD_THEME_SET,      /* arg = theme_mode_t */
    CMD_CALIBRATE,
    CMD_GAME_START,
    CMD_GAME_RESET,
    CMD_GAME_PAUSE,
    CMD_BEEP_TEST,
    CMD_TEST_LED
} ui_cmd_t;

typedef enum {
    EV_KEY0 = 1,
    EV_TOUCH_DOWN,
    EV_TOUCH_UP,
    EV_TOUCH_MOVE,
    EV_GESTURE_WAVE,
    EV_SHAKE_ALERT,
    EV_CALIB_DONE,
    EV_WEB_CMD
} event_type_t;

typedef struct {
    event_type_t type;
    int64_t      ts_ms;
    int          x, y;  /* 触摸：屏幕坐标；EV_WEB_CMD：x = ui_cmd_t，y = 参数 */
    int          arg;
} app_event_t;

typedef enum {
    FB_NONE = 0,
    FB_CLICK,       /* 触摸点击 / 切页 / 校准完成 */
    FB_WALL,        /* 滚球撞墙 */
    FB_STAR,        /* 吃星 */
    FB_HOLE,        /* 进洞过关 */
    FB_TRAP,        /* 碰陷阱 */
    FB_CLEAR,       /* 过关横幅 */
    FB_WIN,         /* 全部通关 */
    FB_ALERT,       /* 晃动报警 */
    FB_BOOT,        /* 启动自检 */
    FB_TEST_BEEP,   /* SYSTEM 页测试蜂鸣器 */
    FB_TEST_LED,    /* SYSTEM 页测试 LED */
    FB_PATTERN_COUNT
} fb_pattern_t;

/* ======================== 配置 ======================== */

typedef struct {
    int  swap_xy, flip_x, flip_y;   /* IMU，沿用 gravity_ball 的 -s -x -y */
    int  fps;                       /* UI 帧率 15..60，默认 30 */
    int  http_port;                 /* 0 = 不启动 HTTP */
    int  log_level;
    int  als_night_th, als_day_th;  /* 自动主题 ALS 迟滞阈值 */
    int  ps_delta;                  /* 挥手：ps > 基线 + ps_delta */
    theme_mode_t init_theme_mode;   /* 启动主题模式（默认夜间固定，避免屏下光感误闪） */
    int  wave_enable;               /* 挥手切页开关（默认 0 关闭，可 --wave 开启） */
    int  touch_enable;
    int  touch_swap, touch_flip_x, touch_flip_y;
    char touch_dev[64];             /* 空 = 自动探测 */
} app_config_t;

/* ======================== 快照 ======================== */

/* state_snapshot() 加锁整体值拷贝；调用者拿到后随意使用，互不影响 */
typedef struct {
    imu_sample_t   imu;
    light_sample_t light;

    hist_sample_t  hist[IMU_HIST_LEN];
    int            hist_head;       /* 下一次写入的下标 */
    int            hist_count;      /* 有效点数 0..IMU_HIST_LEN */

    game_status_t  game;
    page_id_t      page;
    theme_mode_t   theme_mode;
    theme_t        theme;

    uint32_t       fps;
    uint32_t       alerts;
    uint32_t       events_total;
    uint32_t       http_requests;
    uint32_t       ev_overflow;
    int64_t        uptime_ms;       /* state_snapshot 时实时计算，不存 */

    uint8_t        dev_ok[DEV_COUNT];
    char           touch_name[TOUCH_NAME_LEN];
} app_snapshot_t;

/* ======================== 枚举 -> 字符串 ======================== */

static inline const char *page_name(page_id_t p)
{
    switch (p) {
    case PAGE_MONITOR: return "monitor";
    case PAGE_BALL:    return "ball";
    case PAGE_SYSTEM:  return "system";
    default:           return "unknown";
    }
}

static inline const char *theme_name(theme_t t)
{
    return (t == THEME_DAY) ? "day" : "night";
}

static inline const char *theme_mode_name(theme_mode_t m)
{
    switch (m) {
    case THEME_MODE_DAY:   return "day";
    case THEME_MODE_NIGHT: return "night";
    default:               return "auto";
    }
}

static inline const char *game_state_name(game_state_t s)
{
    switch (s) {
    case GAME_RUNNING: return "running";
    case GAME_CLEAR:   return "clear";
    case GAME_WIN:     return "win";
    case GAME_PAUSED:  return "paused";
    default:           return "idle";
    }
}

static inline const char *dev_name(dev_id_t d)
{
    switch (d) {
    case DEV_FB:       return "fb";
    case DEV_ICM20608: return "icm20608";
    case DEV_AP3216C:  return "ap3216c";
    case DEV_BEEP:     return "beep";
    case DEV_GPIOLED:  return "gpioled";
    case DEV_KEY0:     return "key0";
    case DEV_TOUCH:    return "touch";
    case DEV_HTTP:     return "http";
    default:           return "?";
    }
}

static inline const char *thread_name(thread_id_t t)
{
    switch (t) {
    case TID_SENSOR:   return "sensor";
    case TID_INPUT:    return "input";
    case TID_UI:       return "ui";
    case TID_FEEDBACK: return "feedback";
    case TID_HTTP:     return "http";
    default:           return "?";
    }
}

#endif /* POSTURE_TYPES_H */
