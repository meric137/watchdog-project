#ifndef PROCESS_MANAGER_H
#define PROCESS_MANAGER_H

#include <sys/types.h>
#include <stdbool.h>

#define WORKER_COUNT 2
#define MAX_RESTARTS 3
#define SHUTDOWN_TIMEOUT 3

typedef enum {
    NOT_STARTED,
    RUNNING,
    STOPPED,
    EXITED,
    FAILED,
    LIMIT_REACHED
} WorkerState;

typedef struct {
    const char *name;
    const char *mode;
    const char *seconds;
    pid_t pid;  // Zero once the slot has no live or unreaped child.
    unsigned restarts;
    WorkerState state;
} Worker;

void workers_init(Worker workers[], const char *seconds, bool stubborn);
int worker_start(Worker *worker);
int workers_reap(Worker workers[], bool shutting_down);
int workers_wait_for_exit(Worker workers[]);
void workers_report(const Worker workers[]);
void workers_signal(const Worker workers[], int signal_number);
int workers_active(const Worker workers[]);

#endif
