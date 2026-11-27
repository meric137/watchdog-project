"""Linux integration tests. Only signal verified children created by this test."""
import os
import pty
import re
import shutil
import signal
import subprocess
import tempfile
import time
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]


def until(check, timeout=8):
    end = time.monotonic() + timeout
    while time.monotonic() < end:
        value = check()
        if value:
            return value
        time.sleep(0.025)
    raise AssertionError('timed out waiting for condition')


class Scenario:
    def __init__(self, folder):
        self.folder = Path(folder)
        for name in ('watchdog', 'worker'):
            shutil.copy2(ROOT / name, self.folder / name)
        self.log_path = self.folder / 'watchdog.log'
        self.proc = None
        self.pid = None
        self.tty = None

    def log(self):
        return self.log_path.read_text() if self.log_path.is_file() else ''

    def expect(self, pattern):
        return until(lambda: re.search(pattern, self.log(), re.MULTILINE))

    def start(self, *args, terminal=False):
        if terminal:
            pid, fd = pty.fork()
            if pid == 0:
                os.chdir(self.folder)
                os.execv('./watchdog', ['./watchdog', *args])
            self.pid, self.tty = pid, fd
        else:
            self.proc = subprocess.Popen(['./watchdog', *args], cwd=self.folder,
                                         stdout=subprocess.DEVNULL, start_new_session=True)
            self.pid = self.proc.pid
        self.expect(r'WATCHDOG_START pid=' + str(self.pid))
        return self

    def worker(self, name, attempt=0):
        match = self.expect(rf'START name={name} pid=(\d+) restarts={attempt}(?:\n|$)')
        return int(match[1])

    def verify(self, pid):
        # The target must still be our watchdog's child and execute our test worker.
        status = Path(f'/proc/{pid}/status')
        def check():
            try:
                parent = re.search(r'^PPid:\s*(\d+)', status.read_text(), re.M)
                exe = Path(os.readlink(f'/proc/{pid}/exe'))
                return parent and int(parent[1]) == self.pid and exe == self.folder / 'worker'
            except (FileNotFoundError, ProcessLookupError):
                return False
        until(check)

    def signal_worker(self, pid, signo):
        self.verify(pid)
        os.kill(pid, signo)

    def stop(self, signo=signal.SIGTERM):
        if self.tty is not None:
            os.write(self.tty, b'\x03')  # real terminal Ctrl+C / foreground group SIGINT
        else:
            os.kill(self.pid, signo)
        if self.proc is not None:
            assert self.proc.wait(timeout=8) == 0
        else:
            done = until(lambda: (r if (r := os.waitpid(self.pid, os.WNOHANG))[0] else None))
            assert os.waitstatus_to_exitcode(done[1]) == 0
        self.pid = None
        self.expect(r'WATCHDOG_EXIT code=0')

    def cleanup(self):
        if self.pid is not None:
            try:
                os.kill(self.pid, signal.SIGTERM)
                if self.proc is not None:
                    self.proc.wait(timeout=5)
                else:
                    until(lambda: (r if (r := os.waitpid(self.pid, os.WNOHANG))[0] else None), 5)
            except (ProcessLookupError, ChildProcessError):
                pass
            except (subprocess.TimeoutExpired, AssertionError):
                # Each watchdog owns a dedicated session/process group in these tests.
                try:
                    os.killpg(self.pid, signal.SIGKILL)
                except ProcessLookupError:
                    pass
                try:
                    os.waitpid(self.pid, 0)
                except ChildProcessError:
                    pass
        if self.tty is not None:
            os.close(self.tty)


def assert_gone(pid):
    assert not Path(f'/proc/{pid}').exists(), f'child {pid} not reaped'


def normal(s):
    s.start('--normal-seconds', '2')
    a, b = s.worker('worker-1'), s.worker('worker-2')
    s.verify(a); s.verify(b)
    os.kill(s.pid, signal.SIGUSR1)
    s.expect(r'STATUS_BEGIN active=2')
    s.expect(rf'STATUS name=worker-1 pid={a} state=RUNNING')
    s.expect(rf'STATUS name=worker-2 pid={b} state=RUNNING')
    s.expect(r'PERIODIC_CHECK active=2')
    s.expect(rf'EXIT name=worker-2 pid={b} code=0 outcome=normal')
    assert_gone(b)
    s.expect(r'PERIODIC_CHECK active=1')
    os.kill(s.pid, signal.SIGUSR1)
    s.expect(r'STATUS name=worker-2 pid=0 state=EXITED restarts=0')
    assert 'RESTART name=worker-2' not in s.log()
    s.stop()
    assert_gone(a)
    s.expect(r'SHUTDOWN_BEGIN signal=15')
    s.expect(rf'SEND name=worker-1 pid={a} signal=15')
    assert 'SHUTDOWN_TIMEOUT' not in s.log()


def restart(s):
    s.start('--normal-seconds', '60')
    b = s.worker('worker-2')
    for attempt in range(4):
        pid = s.worker('worker-1', attempt)
        s.signal_worker(pid, signal.SIGKILL)
        s.expect(rf'SIGNAL_EXIT name=worker-1 pid={pid} signal=9 outcome=unexpected')
        assert_gone(pid)
    s.expect(r'LIMIT name=worker-1 restarts=3')
    os.kill(s.pid, signal.SIGUSR1)
    s.expect(r'STATUS name=worker-1 pid=0 state=LIMIT_REACHED restarts=3')
    assert s.log().count('RESTART name=worker-1') == 3
    assert s.log().count('START name=worker-1 pid=') == 4
    s.stop(); assert_gone(b)


def stopped(s):
    s.start('--normal-seconds', '60')
    a, b = s.worker('worker-1'), s.worker('worker-2')
    s.signal_worker(a, signal.SIGSTOP)
    s.expect(rf'STOPPED name=worker-1 pid={a}')
    os.kill(s.pid, signal.SIGUSR1)
    s.expect(rf'STATUS name=worker-1 pid={a} state=STOPPED')
    s.signal_worker(a, signal.SIGCONT)
    s.expect(rf'CONTINUED name=worker-1 pid={a}')
    s.signal_worker(a, signal.SIGSTOP)
    until(lambda: s.log().count(f'STOPPED name=worker-1 pid={a}') == 2)
    s.stop(); assert_gone(a); assert_gone(b)
    s.expect(rf'SEND name=worker-1 pid={a} signal={signal.SIGCONT.value}')
    assert 'SHUTDOWN_TIMEOUT' not in s.log()


def ctrl_c(s):
    s.start('--normal-seconds', '60', terminal=True)
    a, b = s.worker('worker-1'), s.worker('worker-2')
    s.verify(a); s.verify(b)
    s.stop()
    s.expect(r'SHUTDOWN_BEGIN signal=2')
    s.expect(rf'SEND name=worker-1 pid={a} signal=15')
    s.expect(rf'SEND name=worker-2 pid={b} signal=15')
    assert 'RESTART name=' not in s.log()
    assert_gone(a); assert_gone(b)


def timeout(s):
    s.start('--normal-seconds', '60', '--stubborn')
    a, b = s.worker('worker-1'), s.worker('worker-2')
    s.verify(a); s.verify(b)
    # Verify the stubborn worker has installed SIGTERM ignore before testing.
    def ignoring():
        match = re.search(r'^SigIgn:\s*([0-9a-f]+)', Path(f'/proc/{a}/status').read_text(), re.M)
        return match and int(match[1], 16) & (1 << (signal.SIGTERM - 1))
    until(ignoring)
    start = time.monotonic()
    s.stop()
    assert time.monotonic() - start >= 2.9
    s.expect(r'SHUTDOWN_TIMEOUT escalating=SIGKILL')
    s.expect(rf'SEND name=worker-1 pid={a} signal=9')
    s.expect(rf'SIGNAL_EXIT name=worker-1 pid={a} signal=9 outcome=shutdown')
    assert f'SEND name=worker-2 pid={b} signal=9' not in s.log()
    assert_gone(a); assert_gone(b)


def exec_error(s):
    # Missing executable forces a nonzero exit (127), without signaling other processes.
    (s.folder / 'worker').unlink()
    s.start()
    for name in ('worker-1', 'worker-2'):
        s.expect(rf'EXIT name={name} pid=\d+ code=127 outcome=unexpected')
        s.expect(rf'LIMIT name={name} restarts=3')
        for attempt in range(4):
            assert_gone(s.worker(name, attempt))
    s.stop()


def logger_errors(s):
    s.log_path.mkdir()
    failed = subprocess.run(['./watchdog'], cwd=s.folder, capture_output=True,
                            text=True, timeout=8)
    assert failed.returncode == 1
    assert 'watchdog.log:' in failed.stderr
    s.log_path.rmdir()

    # Writes to /dev/full always fail with ENOSPC on Linux.
    s.log_path.symlink_to('/dev/full')
    errors = s.folder / 'stderr.txt'
    with errors.open('w') as stderr:
        s.proc = subprocess.Popen(['./watchdog', '--normal-seconds', '60'],
                                  cwd=s.folder, stdout=subprocess.DEVNULL,
                                  stderr=stderr, start_new_session=True)
    s.pid = s.proc.pid
    children = Path(f'/proc/{s.pid}/task/{s.pid}/children')

    def worker_pids():
        pids = [int(pid) for pid in children.read_text().split()]
        return pids if len(pids) == 2 else None

    pids = until(worker_pids)
    for pid in pids:
        s.verify(pid)
    s.proc.terminate()
    assert s.proc.wait(timeout=8) == 1
    s.pid = None
    assert errors.read_text().count('watchdog: log write:') == 1
    for pid in pids:
        assert_gone(pid)


for title, test in (
    ('Normal operation, SIGUSR1, SIGALRM, normal exit and SIGTERM', normal),
    ('Unexpected exit, exactly three restarts, restart limit', restart),
    ('Stopped and continued state reporting and shutdown of a stopped worker', stopped),
    ('Real terminal Ctrl+C and child reaping', ctrl_c),
    ('Graceful shutdown timeout and SIGKILL fallback', timeout),
    ('Nonzero exit (exec failure) and bounded restart', exec_error),
    ('Log open and write failures and child reaping', logger_errors),
):
    with tempfile.TemporaryDirectory(prefix='watchdog-test-') as folder:
        scenario = Scenario(folder)
        try:
            test(scenario)
            if scenario.log_path.is_file():
                lines = scenario.log().splitlines()
                assert lines and all(
                    re.match(r'^\[\d{4}-\d\d-\d\d \d\d:\d\d:\d\d\] \S', line)
                    for line in lines
                ), 'invalid log timestamp'
            print('PASS:', title, flush=True)
        except Exception:
            print(scenario.log(), flush=True)
            raise
        finally:
            scenario.cleanup()
print('All integration tests passed.')
