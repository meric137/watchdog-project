#include "process_manager.h"
#include "signal_manager.h"
#include "logger.h"
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <errno.h>
#include <unistd.h>

static int remaining_time(const struct timespec *deadline, struct timespec *left) {
    struct timespec now;
    if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) return -1;
    left->tv_sec = deadline->tv_sec - now.tv_sec;
    left->tv_nsec = deadline->tv_nsec - now.tv_nsec;
    if (left->tv_nsec < 0) {
        --left->tv_sec;
        left->tv_nsec += 1000000000L;
    }
    return left->tv_sec < 0 || (left->tv_sec == 0 && left->tv_nsec == 0) ? 0 : 1;
}

static void report_if_requested(const Worker workers[]) {
    if (status_event) {
        status_event = 0;
        workers_report(workers);
    }
}

static int monitor_workers(Worker workers[]) {
    alarm(1);
    while (!signals_shutdown_pending()) {
        bool periodic = periodic_event != 0;
        periodic_event = 0;
        // Drain child events because several changes can share one SIGCHLD.
        if (child_event || status_event || periodic) {
            child_event = 0;
            if (workers_reap(workers, false) == -1) return -1;
        }
        if (signals_shutdown_pending()) break;
        if (periodic) {
            log_event("PERIODIC_CHECK active=%d", workers_active(workers));
            alarm(1);
        }
        report_if_requested(workers);
        if (signals_wait(NULL) == -1) {
            perror("pselect");
            return -1;
        }
    }
    return 0;
}

static int shutdown_workers(Worker workers[]) {
    alarm(0);
    log_event("SHUTDOWN_BEGIN signal=%d timeout=%d", signals_shutdown_pending(),
              SHUTDOWN_TIMEOUT);
    workers_signal(workers, SIGTERM);

    int result = 0;
    // Wall-clock changes must not shorten or extend the shutdown timeout.
    struct timespec deadline;
    if (clock_gettime(CLOCK_MONOTONIC, &deadline) == -1) {
        perror("clock_gettime");
        result = -1;
    } else {
        deadline.tv_sec += SHUTDOWN_TIMEOUT;
        for (;;) {
            if (workers_reap(workers, true) == -1) {
                result = -1;
                break;
            }
            report_if_requested(workers);
            if (!workers_active(workers)) return 0;

            struct timespec left;
            int time_left = remaining_time(&deadline, &left);
            if (time_left == 0) break;
            if (time_left == -1) {
                perror("clock_gettime");
                result = -1;
                break;
            }
            if (signals_wait(&left) == -1) {
                perror("pselect");
                result = -1;
                break;
            }
        }
    }

    log_event(result == 0 ? "SHUTDOWN_TIMEOUT escalating=SIGKILL"
                          : "SHUTDOWN_ERROR escalating=SIGKILL");
    workers_signal(workers, SIGKILL);
    // Once forced to exit, children can be reaped without another timed wait.
    if (workers_wait_for_exit(workers) == -1) result = -1;
    return result;
}

int main(int argc, char *argv[]) {
    const char *seconds = "15";
    bool stubborn = false;
    for (int i = 1; i < argc; ++i) {
        if (strcmp(argv[i], "--stubborn") == 0) {
            stubborn = true;
        } else if (strcmp(argv[i], "--normal-seconds") == 0 && i + 1 < argc) {
            char *end;
            errno = 0;
            seconds = argv[++i];
            long n = strtol(seconds, &end, 10);
            if (errno || end == seconds || *end || n < 1 || n > 86400) {
                fputs("--normal-seconds must be 1..86400\n", stderr);
                return 2;
            }
        } else {
            fputs("Usage: ./watchdog [--normal-seconds N] [--stubborn]\n", stderr);
            return 2;
        }
    }
    if (signals_init() == -1) {
        perror("signals_init");
        return 1;
    }
    if (logger_open("watchdog.log") == -1) {
        perror("watchdog.log");
        return 1;
    }
    Worker workers[WORKER_COUNT];
    workers_init(workers, seconds, stubborn);
    log_event("WATCHDOG_START pid=%ld", (long)getpid());
    printf("Watchdog PID: %ld; log: watchdog.log\n", (long)getpid());
    fflush(stdout);
    int result = 0;
    for (int i = 0; i < WORKER_COUNT; ++i) {
        if (worker_start(&workers[i]) == -1) {
            result = 1;
            break;
        }
    }
    if (!result && monitor_workers(workers) == -1) result = 1;
    if (shutdown_workers(workers) == -1) result = 1;
    log_event("WATCHDOG_EXIT code=%d", result);
    if (logger_close() == -1) result = 1;
    return result;
}
