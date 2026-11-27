#include "signal_manager.h"
#include <sys/select.h>
#include <stddef.h>
#include <errno.h>

volatile sig_atomic_t child_event = 0;
volatile sig_atomic_t periodic_event = 0;
volatile sig_atomic_t status_event = 0;
volatile sig_atomic_t shutdown_event = 0;
static sigset_t watched;
static sigset_t wait_mask;
static const int managed[] = {SIGCHLD, SIGUSR1, SIGINT, SIGTERM, SIGALRM};

static void handle_signal(int signo) {
    if (signo == SIGCHLD) child_event = 1;
    else if (signo == SIGALRM) periodic_event = 1;
    else if (signo == SIGUSR1) status_event = 1;
    else if (!shutdown_event && (signo == SIGINT || signo == SIGTERM))
        shutdown_event = signo;
}

int signals_init(void) {
    sigemptyset(&watched);
    for (size_t i = 0; i < sizeof managed / sizeof managed[0]; ++i)
        sigaddset(&watched, managed[i]);
    // Block managed signals during ordinary control flow; pselect unblocks atomically.
    if (sigprocmask(SIG_BLOCK, &watched, &wait_mask) == -1) return -1;
    struct sigaction action = {0};
    action.sa_handler = handle_signal;
    action.sa_mask = watched;
    for (size_t i = 0; i < sizeof managed / sizeof managed[0]; ++i) {
        sigdelset(&wait_mask, managed[i]);
        if (sigaction(managed[i], &action, NULL) == -1) return -1;
    }
    return 0;
}

int signals_wait(const struct timespec *timeout) {
    if (pselect(0, NULL, NULL, NULL, timeout, &wait_mask) == -1 && errno != EINTR)
        return -1;
    return 0;
}

int signals_shutdown_pending(void) {
    if (shutdown_event) return shutdown_event;
    sigset_t pending;
    if (sigpending(&pending) == 0) {
        if (sigismember(&pending, SIGTERM) == 1) return SIGTERM;
        if (sigismember(&pending, SIGINT) == 1) return SIGINT;
    }
    return 0;
}

int signals_prepare_child(void) {
    struct sigaction action = {0};
    sigemptyset(&action.sa_mask);
    for (size_t i = 0; i < sizeof managed / sizeof managed[0]; ++i) {
        // Terminal Ctrl+C reaches the whole process group, even before exec.
        action.sa_handler = managed[i] == SIGINT ? SIG_IGN : SIG_DFL;
        if (sigaction(managed[i], &action, NULL) == -1) return -1;
    }
    return sigprocmask(SIG_SETMASK, &wait_mask, NULL);
}
