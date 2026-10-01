#ifndef LOG_H
#define LOG_H

void log_infof(const char *fmt, ...)  __attribute__((format(printf, 1, 2)));
void log_warnf(const char *fmt, ...)  __attribute__((format(printf, 1, 2)));
void log_errorf(const char *fmt, ...) __attribute__((format(printf, 1, 2)));

#endif /* LOG_H */
