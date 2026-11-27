#include <signal.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <errno.h>
#include <unistd.h>

static volatile sig_atomic_t stop_requested;

static void stop_handler(int signo) {
    (void)signo;
    stop_requested = 1;
}

int main(int argc, char *argv[]) {
    if (argc != 3) return 2;
    struct sigaction action = {0};
    sigemptyset(&action.sa_mask);
    action.sa_handler = strcmp(argv[1], "stubborn") == 0 ? SIG_IGN : stop_handler;
    if (sigaction(SIGTERM, &action, NULL) == -1) return 1;
    // The supervisor handles terminal Ctrl+C and then sends SIGTERM.
    action.sa_handler = SIG_IGN;
    if (sigaction(SIGINT, &action, NULL) == -1) return 1;
    int timed_exit = strcmp(argv[1], "normal") == 0;
    long seconds = strtol(argv[2], NULL, 10);
    struct timespec start, now;
    if (clock_gettime(CLOCK_MONOTONIC, &start) == -1) return 1;
    while (!stop_requested) {
        if (timed_exit) {
            if (clock_gettime(CLOCK_MONOTONIC, &now) == -1) return 1;
            time_t elapsed = now.tv_sec - start.tv_sec;
            if (elapsed > seconds || (elapsed == seconds && now.tv_nsec >= start.tv_nsec))
                return 0;
        }
        struct timespec delay = {0, 100000000L};
        if (nanosleep(&delay, NULL) == -1 && errno != EINTR) return 1;
    }
    return 0;
}
