#ifndef SIGNAL_MANAGER_H
#define SIGNAL_MANAGER_H

#include <signal.h>
#include <time.h>

// Handlers set these flags while the main loop waits in pselect.
extern volatile sig_atomic_t child_event;
extern volatile sig_atomic_t periodic_event;
extern volatile sig_atomic_t status_event;

int signals_init(void);
int signals_wait(const struct timespec *timeout);
int signals_shutdown_pending(void);
int signals_prepare_child(void);

#endif
