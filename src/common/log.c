#include "common/log.h"

#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <pthread.h>

/*
 * 串口日志：一行一条，格式 [ 秒.毫秒] 级别 内容
 * 多线程共享 stdout，用互斥量串行化，每行 fflush 保证串口实时可见。
 */

static int g_log_level = LOG_LEVEL_INFO;
static pthread_mutex_t g_log_lock = PTHREAD_MUTEX_INITIALIZER;

void log_set_level(int level)
{
    if (level < LOG_LEVEL_ERR)   level = LOG_LEVEL_ERR;
    if (level > LOG_LEVEL_DEBUG) level = LOG_LEVEL_DEBUG;
    g_log_level = level;
}

int log_get_level(void)
{
    return g_log_level;
}

void log_printf(int level, const char *tag, const char *fmt, ...)
{
    va_list ap;
    struct timespec ts;
    long long ms;

    if (level > g_log_level) return;

    clock_gettime(CLOCK_MONOTONIC, &ts);
    ms = (long long)ts.tv_sec * 1000LL + ts.tv_nsec / 1000000L;

    pthread_mutex_lock(&g_log_lock);
    fprintf(stdout, "[%4lld.%03lld] %s ",
            (long long)(ms / 1000), (long long)(ms % 1000), tag);
    va_start(ap, fmt);
    vfprintf(stdout, fmt, ap);
    va_end(ap);
    fputc('\n', stdout);
    fflush(stdout);
    pthread_mutex_unlock(&g_log_lock);
}
