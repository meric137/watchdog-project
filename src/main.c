#include "process_manager.h"
#include "signal_manager.h"
#include "logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

static int remaining(const struct timespec *deadline, struct timespec *left) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) return -1;
    left->tv_sec = deadline->tv_sec - now.tv_sec;
    left->tv_nsec = deadline->tv_nsec - now.tv_nsec;
    if (left->tv_nsec < 0) { --left->tv_sec; left->tv_nsec += 1000000000L; }
    return left->tv_sec < 0 || (left->tv_sec == 0 && left->tv_nsec == 0) ? 0 : 1;
}

int main(int argc, char *argv[]) {
    const char *seconds = "15";
    bool stubborn = false;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--stubborn") == 0) stubborn = true;
        else if (strcmp(argv[i], "--normal-seconds") == 0 && i + 1 < argc) {
            char *end;
            errno = 0;
            seconds = argv[++i];
            long n = strtol(seconds, &end, 10);
            if (errno || end == seconds || *end || n < 1 || n > 86400) {
                fputs("--normal-seconds must be 1..86400\n", stderr); return 2;
            }
        } else {
            fputs("Usage: ./watchdog [--normal-seconds N] [--stubborn]\n", stderr); return 2;
        }
    }
    if (signals_init() == -1) { perror("signals_init"); return 1; }
    if (logger_open("watchdog.log") == -1) { perror("watchdog.log"); return 1; }
    Worker workers[WORKER_COUNT];
    workers_init(workers, seconds, stubborn);
    log_event("WATCHDOG_START pid=%ld", (long)getpid());
    printf("Watchdog PID: %ld; log: watchdog.log\n", (long)getpid());
    fflush(stdout);
    int result = 0;
    bool stopping = false, forced = false;
    struct timespec deadline = {0};
    for (int i = 0; i < WORKER_COUNT; ++i) {
        if (signals_shutdown_pending()) break;
        if (worker_start(&workers[i]) == -1) { result = 1; break; }
    }
    alarm(1);
    for (;;) {
        int signo = signals_shutdown_pending();
        if (!stopping && (signo || result)) {
            stopping = true;
            alarm(0);
            log_event("SHUTDOWN_BEGIN signal=%d timeout=%d", signo, SHUTDOWN_TIMEOUT);
            workers_signal(workers, SIGTERM);
            if (clock_gettime(CLOCK_MONOTONIC, &deadline) == -1) {
                perror("clock_gettime"); result = 1;
                workers_signal(workers, SIGKILL); forced = true;
            } else deadline.tv_sec += SHUTDOWN_TIMEOUT;
        }
        // Drain all available child events; multiple SIGCHLD signals can coalesce.
        // Also refresh state before reporting or completing shutdown.
        bool periodic = periodic_event != 0;
        periodic_event = 0;
        if (child_event || status_event || stopping || periodic) {
            child_event = 0;
            if (workers_reap(workers, stopping) == -1) result = 1;
        }
        if (periodic && !stopping) {
            log_event("PERIODIC_CHECK active=%d", workers_active(workers));
            alarm(1);
        }
        if (status_event) { status_event = 0; workers_report(workers); }
        if (stopping && !workers_active(workers)) break;
        if (!stopping && (result || signals_shutdown_pending())) continue;
        struct timespec left;
        const struct timespec *timeout = NULL;
        if (stopping && !forced) {
            int time_left = remaining(&deadline, &left);
            if (time_left <= 0) {
                if (time_left == -1) { perror("clock_gettime"); result = 1; }
                log_event("SHUTDOWN_TIMEOUT escalating=SIGKILL");
                workers_signal(workers, SIGKILL);
                forced = true;
                continue;
            }
            timeout = &left;
        }
        if (signals_wait(timeout) == -1 && errno != EINTR) {
            perror("pselect"); result = 1;
        }
    }
    log_event("WATCHDOG_EXIT code=%d", result);
    logger_close();
    return result;
}
