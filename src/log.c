#include "log.h"

#include <pthread.h>
#include <stdarg.h>
#include <stdio.h>
 
static pthread_mutex_t g_log_mu = PTHREAD_MUTEX_INITIALIZER;

static void log_vemit(const char *level, const char *fmt, va_list ap) {
    pthread_mutex_lock(&g_log_mu);
    fprintf(stderr, "[%s] ", level);
    vfprintf(stderr, fmt, ap);
    fputc('\n', stderr);
    pthread_mutex_unlock(&g_log_mu);
}

void log_infof(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vemit("info", fmt, ap);
    va_end(ap);
}

void log_warnf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vemit("warn", fmt, ap);
    va_end(ap);
}

void log_errorf(const char *fmt, ...) {
    va_list ap;
    va_start(ap, fmt);
    log_vemit("error", fmt, ap);
    va_end(ap);
}
