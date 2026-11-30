"""One bounded passive log reader, collected during the startup health window.

Only its own log child may be terminated. No IOKit, driver or display calls.
Parsing and the existing dual-display evidence policy remain in startup.py.
"""
import os
import selectors
import subprocess
import time

MAX_BYTES = 1024 * 1024

class CounterReader:
    def __init__(self, pid, since, outer_deadline):
        if type(pid) is not int or pid <= 0 or outer_deadline <= time.monotonic():
            raise RuntimeError('invalid counter-reader owner/deadline')
        self.pid, self.since = pid, since
        self.deadline = min(outer_deadline, time.monotonic() + 35)
        self.buffers = {'stdout': bytearray(), 'stderr': bytearray()}
        self.timed_out, self.closed = False, False
        predicate = ('processIdentifier == %d AND eventMessage CONTAINS "Navi48Metal:" '
                     'AND eventMessage CONTAINS "counters: presents"') % pid
        self.command = ['/usr/bin/log', 'stream', '--style', 'ndjson', '--level', 'debug',
                        '--predicate', predicate, '--timeout', '30']
        self.selector = selectors.DefaultSelector()
        self.process = subprocess.Popen(self.command, stdin=subprocess.DEVNULL,
            stdout=subprocess.PIPE, stderr=subprocess.PIPE,
            env={'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C'})
        try:
            for name in self.buffers:
                pipe = getattr(self.process, name)
                os.set_blocking(pipe.fileno(), False)
                self.selector.register(pipe, selectors.EVENT_READ, name)
        except BaseException:
            self.close()
            raise

    def drain(self, wait=0):
        if self.closed:
            return
        # Bound work even if an unexpected producer floods the pipe.
        for _ in range(40):
            events = self.selector.select(wait)
            wait = 0
            if not events:
                return
            for key, _ in events:
                block = os.read(key.fd, 65536)
                if not block:
                    self.selector.unregister(key.fileobj)
                    continue
                self.buffers[key.data].extend(block)
                if sum(map(len, self.buffers.values())) > MAX_BYTES:
                    raise RuntimeError('counter-reader output exceeded bound')
        raise RuntimeError('counter-reader drain exceeded bound')

    def finish(self):
        if self.closed:
            raise RuntimeError('counter reader already consumed')
        try:
            while self.selector.get_map() and time.monotonic() < self.deadline:
                self.drain(min(.1, max(0, self.deadline - time.monotonic())))
            if not self.selector.get_map():
                # EOF is not permission to mask an early nonzero exit.
                self.process.wait(timeout=.5)
            self.timed_out = time.monotonic() >= self.deadline and self.process.poll() is None
            if self.timed_out:
                self._stop_child()
            else:
                self.process.wait(timeout=.5)
            self.drain()
            if self.buffers['stderr']:
                raise RuntimeError('counter reader emitted stderr diagnostics')
            if not self.timed_out and self.process.returncode != 0:
                raise RuntimeError('counter reader failed: ' + str(self.process.returncode))
            return bytes(self.buffers['stdout']).decode('utf-8', errors='strict')
        finally:
            self.close()

    def _stop_child(self):
        if self.process.poll() is None:
            self.process.terminate()
            try:
                self.process.wait(timeout=.25)
            except subprocess.TimeoutExpired:
                self.process.kill()
                self.process.wait(timeout=.25)

    def close(self):
        if self.closed:
            return
        self._stop_child()
        self.selector.close()
        self.process.stdout.close()
        self.process.stderr.close()
        self.closed = True
