# POSIX Watchdog

A C11 process supervisor for Sakarya University's Systems Programming Project 1.
It starts two child processes, reports their state through POSIX signals,
restarts failed workers within a fixed limit, and reaps them during shutdown.

## Installation on Ubuntu

The application requires Linux, a C11 compiler with POSIX.1-2008 support, and
GNU Make. The integration tests use Python 3.9 or later and its standard library.

```sh
sudo apt install build-essential git python3
git clone https://github.com/meric137/watchdog-project.git
cd watchdog-project
```

## Build and run

```sh
make
./watchdog
```

Run from the project directory so the supervisor can execute `./worker`.
`make` produces the `watchdog` and `worker` executables. At startup the watchdog
prints its PID and appends timestamped records to `watchdog.log`.

- `worker-1` runs until it receives SIGTERM or is terminated externally.
- `worker-2` exits successfully after 15 seconds by default.
- An unexpected exit triggers at most three restart attempts per worker slot.
  A successful exit ends supervision for that slot.
- `alarm(1)` schedules periodic SIGALRM checks. Each check logs the number
  of children that still have an active PID.
- The watchdog remains available for status requests even if both workers stop.
- Shutdown sends SIGTERM to active children and waits up to three seconds
  using a monotonic clock. The watchdog sends SIGKILL to any remaining children
  and reaps them before exiting.

| Option | Behavior |
|---|---|
| `--normal-seconds N` | Sets the successful exit time for worker-2. Accepts integers from 1 to 86400. |
| `--stubborn` | Makes worker-1 ignore SIGTERM so the shutdown timeout can be tested. |

```sh
./watchdog --normal-seconds 60
./watchdog --stubborn --normal-seconds 60
```

## Signal examples

In terminal 1, run `./watchdog --normal-seconds 60`. In terminal 2, inspect the
log and replace the following PID placeholders with the actual logged values.
Confirm the watchdog PID and the worker's parent PID before sending a signal.

```sh
tail -n 20 watchdog.log
ps -o pid,ppid,stat,args -p WATCHDOG_PID,WORKER_PID
kill -USR1 WATCHDOG_PID
```

For unexpected termination, choose worker-1, verify that its PPID equals the
watchdog PID and the command is the test `worker`, then run:

```sh
kill -KILL WORKER_PID
```

Repeat using the NEW worker-1 PID from the log and verify its identity each time.
After the fourth unexpected termination, the log must contain `LIMIT`, with
exactly three `RESTART` events for that worker in this run.

```sh
kill -TERM WATCHDOG_PID
```

For a separate Ctrl+C test, start a new watchdog in the foreground, wait for
both START records, and press Ctrl+C in that terminal. Check `SHUTDOWN_BEGIN
signal=2` and `WATCHDOG_EXIT`. For normal termination, use
`./watchdog --normal-seconds 2` and inspect the `EXIT ... code=0` record.

## Automated integration tests

```sh
make clean
make
make test
```

Tests use isolated temporary folders, verify child PID/PPID/executable identity
before sending worker signals, and test a real Ctrl+C through a pseudo-terminal.
They check reaping using Linux `/proc`, including after shutdown escalation
and log errors. The supervisor and worker are both C and use POSIX interfaces.
See `docs/test-results.txt` for the recorded run.

## Module responsibilities

| File | Responsibility |
|---|---|
| `src/main.c` | Argument parsing, main event loop, monotonic shutdown deadline |
| `src/signal_manager.c` | `sigaction`, signal-safe flags, signal masks and `pselect` |
| `src/process_manager.c` | `fork`, `execl`, `waitpid`, restart policy, status and `kill` |
| `src/logger.c` | Timestamped, flushed log records; close-on-exec log descriptor |
| `include/` | Module interfaces, signal flags, and the worker data model |
| `workers/worker.c` | Demonstration child behavior |
| `tests/test_scenarios.sh` | Test entry point |
| `tests/test_scenarios.py` | Automated Linux integration scenarios |
| `docs/REPORT.pdf` | Design and test report |

## Signal safety and lifecycle

The supervisor blocks managed signals outside `pselect`. Its handlers only
assign `volatile sig_atomic_t` flags. `pselect` atomically unblocks managed
signals while sleeping, avoiding the check-then-sleep race. `waitpid` drains
all available child events because standard signals may coalesce. The child
resets the watchdog's handlers and restores an unblocked mask for managed
signals before `execl`. It ignores terminal SIGINT, so the supervisor can
coordinate shutdown for the foreground process group. A stopped worker
receives SIGCONT during shutdown so it can handle SIGTERM.

`RUNNING` describes a live child between stop notifications. `STOPPED` and
continuation are tracked with `WUNTRACED` and `WCONTINUED`.
After reaping, the active PID is cleared. `EXITED`, `FAILED`, and
`LIMIT_REACHED` describe inactive worker slots. A restart fork failure leaves
the slot failed and records the error. An exec failure produces exit code 127
and counts as an unexpected termination.

The supervisor manages the two direct children it creates. The logger reports
file errors on standard error. On a write error, the watchdog continues to
supervise and returns failure when it next shuts down.

## Submission

See `docs/SUBMISSION.md` for the submission file list and packaging command.
`docs/sample-log.txt` contains a genuine demonstration log.

## Clean

```sh
make clean
```

This removes compiled files and the local `watchdog.log`.
