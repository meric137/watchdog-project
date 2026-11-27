# POSIX Watchdog — Project 1

A modular C11 process supervisor that uses POSIX process creation, signals,
child reaping, timestamped logging, bounded restart, and graceful shutdown.

## Build and run (Linux)

Requirements: a POSIX-compatible C compiler, GNU make, and Linux. The automated
integration tests additionally require Python 3.9+ (standard library only).

```sh
make
./watchdog
```

Run from the project directory because the supervisor executes `./worker`.
`make` builds both `watchdog` (the required executable) and `worker`.
The supervisor prints its PID; `watchdog.log` is appended to, not overwritten.

- `worker-1` runs until it receives SIGTERM (or is killed).
- `worker-2` exits successfully after 15 seconds by default.
- An unexpected exit triggers at most three restart attempts per logical worker,
  for at most four starts including the original. A successful exit is not restarted.
- SIGALRM triggers a periodic child-state check every second using alarm().
- The watchdog remains available for status requests even if both workers stop.
- Shutdown sends SIGTERM, waits up to three seconds using a monotonic clock,
  then sends SIGKILL only to remaining children and reaps them.

Optional demonstration arguments:

```sh
./watchdog --normal-seconds 60
./watchdog --stubborn --normal-seconds 60
```

`--stubborn` makes worker-1 ignore SIGTERM to exercise the timeout path. Use it
only for testing. `--normal-seconds N` accepts integers from 1 to 86400.

## Manual test

In terminal 1, run `./watchdog --normal-seconds 60`. In terminal 2, inspect the
log and replace the following PID placeholders with the actual logged values.
Do not include the angle brackets or send signals to unrelated processes.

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
make test
```

Tests use isolated temporary folders, verify child PID/PPID/executable identity
before sending worker signals, and test a real Ctrl+C through a pseudo-terminal.
They check process reaping using Linux `/proc`. Python is used only for testing;
the supervisor and worker are both C and use POSIX interfaces.

## Module responsibilities

| File | Responsibility |
|---|---|
| `src/main.c` | Argument parsing, main event loop, monotonic shutdown deadline |
| `src/signal_manager.c` | `sigaction`, signal-safe flags, signal masks and `pselect` |
| `src/process_manager.c` | `fork`, `execl`, `waitpid`, restart policy, status and `kill` |
| `src/logger.c` | Timestamped, flushed log records; close-on-exec log descriptor |
| `workers/worker.c` | Demonstration child behavior |
| `tests/test_scenarios.sh` | Test entry point |
| `tests/test_scenarios.py` | Automated Linux integration scenarios |
| `docs/REPORT.pdf` | Design and test report |

## Signal safety and lifecycle

The supervisor blocks managed signals outside `pselect`. Its handlers only
assign `volatile sig_atomic_t` flags. `pselect` atomically unblocks managed
signals while sleeping, avoiding the check-then-sleep race. `waitpid` drains
all available child events because standard signals may coalesce. The worker
restores the inherited signal configuration before exec and installs its own
SIGTERM and SIGINT dispositions. No process creation, logging, or memory
allocation takes place in any handler. A stopped worker is continued after
SIGTERM so it can terminate; remaining children are force-killed on timeout.

`RUNNING` means a live child not reported stopped; it is not an instantaneous
CPU scheduling state. `STOPPED` is tracked with `WUNTRACED` and `WCONTINUED`.
After reaping, the active PID is cleared. `EXITED`, `FAILED`, and
`LIMIT_REACHED` describe inactive worker slots. A restart fork failure is logged
and leaves the slot failed rather than retrying endlessly. An exec failure
produces exit code 127 and is handled as an unexpected termination.

The test worker is intentionally simple; this supervisor does not manage
arbitrary programs, descendants, or external processes. It cannot clean up
children if the supervisor itself receives uncatchable SIGKILL.

## Submission

See `docs/SUBMISSION.md` for the remaining repository and report steps.
`docs/sample-log.txt` contains an actual demonstration log.

## Clean

```sh
make clean
```

This removes compiled files and the local `watchdog.log`.
