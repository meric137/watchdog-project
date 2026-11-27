#include "process_manager.h"
#include "signal_manager.h"
#include "logger.h"
#include <sys/wait.h>
#include <signal.h>
#include <unistd.h>
#include <errno.h>
#include <string.h>

void workers_init(Worker workers[], const char *seconds, bool stubborn) {
    workers[0] = (Worker){
        .name = "worker-1",
        .mode = stubborn ? "stubborn" : "persistent",
        .seconds = "0",
        .state = NOT_STARTED
    };
    workers[1] = (Worker){
        .name = "worker-2",
        .mode = "normal",
        .seconds = seconds,
        .state = NOT_STARTED
    };
}

static int start_worker(Worker *worker, bool restarting) {
    if (signals_shutdown_pending()) return 0;

    pid_t pid = fork();
    if (pid == 0) {
        // _exit avoids flushing the parent's inherited streams on failure.
        if (signals_prepare_child() == -1) _exit(126);
        execl("./worker", "worker", worker->mode, worker->seconds, (char *)NULL);
        _exit(127);
    }
    int fork_error = errno;
    if (restarting) {
        ++worker->restarts;
        log_event("RESTART name=%s attempt=%u/%d", worker->name, worker->restarts,
                  MAX_RESTARTS);
    }
    if (pid == -1) {
        worker->state = FAILED;
        log_event("FORK_ERROR name=%s error=%s", worker->name, strerror(fork_error));
        return -1;
    }

    worker->pid = pid;
    worker->state = RUNNING;
    log_event("START name=%s pid=%ld restarts=%u", worker->name, (long)pid, worker->restarts);
    return 0;
}

int worker_start(Worker *worker) {
    return start_worker(worker, false);
}

static Worker *find_worker(Worker workers[], pid_t pid) {
    for (int i = 0; i < WORKER_COUNT; ++i)
        if (workers[i].pid == pid) return &workers[i];
    return NULL;
}

static void send_signal(const Worker *worker, int signo) {
    if (kill(worker->pid, signo) == 0) {
        log_event("SEND name=%s pid=%ld signal=%d", worker->name, (long)worker->pid,
                  signo);
    } else if (errno != ESRCH) {
        log_event("KILL_ERROR name=%s pid=%ld signal=%d error=%s", worker->name,
                  (long)worker->pid, signo, strerror(errno));
    }
}

static int reap_workers(Worker workers[], bool shutting_down, int options) {
    int status;
    for (;;) {
        pid_t pid = waitpid(-1, &status, options);
        if (pid == 0) return 0;
        if (pid == -1) {
            if (errno == EINTR) continue;
            if (errno == ECHILD) {
                if (!workers_active(workers)) return 0;
                // The kernel has no children to match these recorded PIDs.
                for (int i = 0; i < WORKER_COUNT; ++i) {
                    if (workers[i].pid > 0) {
                        workers[i].pid = 0;
                        workers[i].state = FAILED;
                    }
                }
            }
            log_event("WAIT_ERROR error=%s", strerror(errno));
            return -1;
        }
        Worker *worker = find_worker(workers, pid);
        if (!worker) continue;
        if (WIFSTOPPED(status)) {
            worker->state = STOPPED;
            log_event("STOPPED name=%s pid=%ld signal=%d", worker->name, (long)pid,
                      WSTOPSIG(status));
            // A stopped child cannot handle SIGTERM until continued.
            if (shutting_down) send_signal(worker, SIGCONT);
            continue;
        }
        if (WIFCONTINUED(status)) {
            worker->state = RUNNING;
            log_event("CONTINUED name=%s pid=%ld", worker->name, (long)pid);
            continue;
        }
        bool normal = false;
        if (WIFEXITED(status)) {
            int code = WEXITSTATUS(status);
            normal = code == 0;
            log_event("EXIT name=%s pid=%ld code=%d outcome=%s", worker->name, (long)pid,
                      code, normal ? "normal" : "unexpected");
        } else if (WIFSIGNALED(status)) {
            log_event("SIGNAL_EXIT name=%s pid=%ld signal=%d outcome=%s", worker->name,
                      (long)pid, WTERMSIG(status), shutting_down ? "shutdown" : "unexpected");
        } else {
            continue;
        }
        worker->pid = 0;
        worker->state = normal ? EXITED : FAILED;
        if (normal || shutting_down || signals_shutdown_pending()) continue;
        if (worker->restarts >= MAX_RESTARTS) {
            worker->state = LIMIT_REACHED;
            log_event("LIMIT name=%s restarts=%u", worker->name, worker->restarts);
            continue;
        }
        (void)start_worker(worker, true);
    }
}

int workers_reap(Worker workers[], bool shutting_down) {
    return reap_workers(workers, shutting_down, WNOHANG | WUNTRACED | WCONTINUED);
}

int workers_wait_for_exit(Worker workers[]) {
    return reap_workers(workers, true, 0);
}

static const char *state_name(WorkerState state) {
    switch (state) {
        case NOT_STARTED: return "NOT_STARTED";
        case RUNNING: return "RUNNING";
        case STOPPED: return "STOPPED";
        case EXITED: return "EXITED";
        case FAILED: return "FAILED";
        case LIMIT_REACHED: return "LIMIT_REACHED";
    }
    return "UNKNOWN";
}

void workers_report(const Worker workers[]) {
    log_event("STATUS_BEGIN active=%d", workers_active(workers));
    for (int i = 0; i < WORKER_COUNT; ++i)
        log_event("STATUS name=%s pid=%ld state=%s restarts=%u", workers[i].name,
                  (long)workers[i].pid, state_name(workers[i].state), workers[i].restarts);
    log_event("STATUS_END");
}

void workers_signal(const Worker workers[], int signo) {
    for (int i = 0; i < WORKER_COUNT; ++i) {
        if (workers[i].pid <= 0) continue;
        send_signal(&workers[i], signo);
        if (signo == SIGTERM && workers[i].state == STOPPED)
            send_signal(&workers[i], SIGCONT);
    }
}

int workers_active(const Worker workers[]) {
    int count = 0;
    for (int i = 0; i < WORKER_COUNT; ++i)
        if (workers[i].pid > 0) ++count;
    return count;
}
