#ifndef POSTURE_LOG_H
#define POSTURE_LOG_H

#ifdef __cplusplus
extern "C" {
#endif

typedef enum {
    LOG_LEVEL_ERR   = 0,
    LOG_LEVEL_WARN  = 1,
    LOG_LEVEL_INFO  = 2,
    LOG_LEVEL_DEBUG = 3
} log_level_t;

void log_set_level(int level);
int  log_get_level(void);
void log_printf(int level, const char *tag, const char *fmt, ...)
    __attribute__((format(printf, 3, 4)));

/* 用法：LOGI("thread %s ready, fps=%d", name, fps); */
#define LOGE(fmt, ...) log_printf(LOG_LEVEL_ERR,   "E", fmt, ##__VA_ARGS__)
#define LOGW(fmt, ...) log_printf(LOG_LEVEL_WARN,  "W", fmt, ##__VA_ARGS__)
#define LOGI(fmt, ...) log_printf(LOG_LEVEL_INFO,  "I", fmt, ##__VA_ARGS__)
#define LOGD(fmt, ...) log_printf(LOG_LEVEL_DEBUG, "D", fmt, ##__VA_ARGS__)

#ifdef __cplusplus
}
#endif

#endif /* POSTURE_LOG_H */
