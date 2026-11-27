#include "logger.h"
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <fcntl.h>
#include <errno.h>

static FILE *log_file;

int logger_open(const char *path) {
    log_file = fopen(path, "a");
    if (!log_file) return -1;
    if (fcntl(fileno(log_file), F_SETFD, FD_CLOEXEC) == -1) {
        int saved = errno;
        fclose(log_file);
        log_file = NULL;
        errno = saved;
        return -1;
    }
    return 0;
}

void log_event(const char *format, ...) {
    char timestamp[32] = "unknown-time";
    time_t now = time(NULL);
    struct tm local;
    if (localtime_r(&now, &local))
        strftime(timestamp, sizeof timestamp, "%Y-%m-%d %H:%M:%S", &local);
    if (!log_file) return;
    int result = fprintf(log_file, "[%s] ", timestamp);
    va_list args;
    va_start(args, format);
    int body = vfprintf(log_file, format, args);
    va_end(args);
    int end = fputc('\n', log_file);
    if (fflush(log_file) == EOF || result < 0 || body < 0 || end == EOF)
        fputs("watchdog: log write failed\n", stderr);
}

void logger_close(void) {
    if (log_file && fclose(log_file) == EOF)
        perror("watchdog: log close");
    log_file = NULL;
}
