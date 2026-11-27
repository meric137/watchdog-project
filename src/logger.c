#include "logger.h"
#include <stdio.h>
#include <stdarg.h>
#include <time.h>
#include <fcntl.h>
#include <errno.h>
#include <stdbool.h>
#include <unistd.h>

static FILE *log_file;
static bool write_failed;

int logger_open(const char *path) {
    int fd = open(path, O_WRONLY | O_APPEND | O_CREAT | O_CLOEXEC, 0666);
    if (fd == -1) return -1;
    log_file = fdopen(fd, "a");
    if (!log_file) {
        int saved = errno;
        close(fd);
        errno = saved;
        return -1;
    }
    write_failed = false;
    return 0;
}

static void log_write_error(void) {
    // Report the first failure and let the supervisor continue reaping children.
    write_failed = true;
    perror("watchdog: log write");
}

void log_event(const char *format, ...) {
    if (!log_file || write_failed) return;

    char timestamp[32];
    const char *label = "unknown-time";
    time_t now = time(NULL);
    struct tm local;
    if (now != (time_t)-1 && localtime_r(&now, &local) &&
        strftime(timestamp, sizeof timestamp, "%Y-%m-%d %H:%M:%S", &local))
        label = timestamp;

    if (fprintf(log_file, "[%s] ", label) < 0) {
        log_write_error();
        return;
    }
    va_list args;
    va_start(args, format);
    int body = vfprintf(log_file, format, args);
    va_end(args);
    if (body < 0 || fputc('\n', log_file) == EOF || fflush(log_file) == EOF)
        log_write_error();
}

int logger_close(void) {
    int result = write_failed ? -1 : 0;
    if (log_file && fclose(log_file) == EOF) {
        perror("watchdog: log close");
        result = -1;
    }
    log_file = NULL;
    return result;
}
