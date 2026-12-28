#!/usr/local/navi48/python/bin/python3
"""One attempt at primary DP + GB-2717FF HDMI1080p60, at the login window.

Installed invocation only: startup.py --run
Explicit HDMI1080 mode preparation before Metal publication. No EFI edits,
unload, withdrawal, reboot, or activation retries.
The separate tests inject an entirely fake Host; they never execute a GPU helper.
"""
import hashlib
import json
import os
from pathlib import Path
import pwd
import re
import signal
import stat
import subprocess
import sys
import tempfile
import time

BASE = Path('/usr/local/navi48/desktop')
STATE = Path('/Library/Application Support/Navi48/desktop-startup-state')
OFF = Path('/private/tmp/n48m-off')
HEADLESS = Path('/private/tmp/n48m-headless-no')
# RELEASE (generic): the driver identities, the aux kext and the macOS build are NOT written into this file any more. The installer
# writes them into manifest.json from the files IT installed (n48-install-root.sh); a missing or partial manifest = nothing runs.
def _release_identity():
    try:
        m = json.loads((BASE / 'manifest.json').read_bytes())
        drivers = {k: (str(v[0]), str(v[1])) for k, v in m['drivers'].items()}
        return drivers, Path(m['aux_kext']), str(m['aux_sha256']), str(m['os_build']), bool(m.get('native_only', True))
    except Exception:
        return {}, None, None, None, True
EXPECTED, AUX, AUX_SHA, OS_BUILD, NATIVE_ONLY = _release_identity()
HELPERS = ('n48nub', 'n48display', 'n48prepare', 'n48activate', 'navi48test')
# roadmap-4k160: optional, manifest-pinned pre-desktop DP160 hold client. Absent
# from the manifest -> never called. Present -> called only with the kernel's
# own opt-in boot argument, once, before the WindowServer handoff.
OPTIONAL_HELPERS = ('dp160hold',)
DP160_PREHOLD_FLAG = 'navi48-dp160-prehold=1'
DP160_PREHOLD_TIMEOUT = 15  # kernel op 3 budget is 12 s
SESSION_READY = 'READY'
SESSION_USER = 'USER'
SESSION_PENDING = 'PENDING'
PREFLIGHT_WAIT_SECONDS = 20
SERVICE_T0 = time.monotonic()   # rc4k: see native_boot_state
DRIVER_WAIT_S = 90              # rc4k: how long a missing Navi48Bringup counts as "not started yet"
WINDOWSERVER_SETTLE_SECONDS = 15  # Upstream n48-autoarm.sh SETTLE_S.
WINDOWSERVER_UID = 88  # Verified local system account on the pinned OS build.


class Refused(RuntimeError):
    pass


def require(ok, message):
    if not ok:
        raise Refused(message)


# A `pgrep` or `ioreg` that times out while the Mac is busy (login items, a compiler) is no evidence that WindowServer or the driver
# changed; watcher.py has the same rule. It is asked again, inside the unchanged startup deadline.
SLOW_LOOKUPS = 3


def counter_stream_records(raw):
    """Parse bounded log-stream NDJSON; warnings/partial JSON never count as proof."""
    require(isinstance(raw, str) and len(raw) <= 1024 * 1024, 'invalid or oversized counter stream')
    records = []
    banner_seen = False
    for line in raw.splitlines():
        if not line.strip():
            continue
        if line.startswith('Filtering the log data using "') and line.endswith('"'):
            require(not banner_seen and not records, 'unexpected counter-stream banner')
            banner_seen = True
            continue
        record = json.loads(line)
        require(isinstance(record, dict), 'counter-stream record is not an object')
        records.append(record)
        require(len(records) <= 128, 'too many counter-stream records')
    return records


def scalars(text, tag):
    matches = re.findall(r'(?<!\S)' + re.escape(tag) + r' v(\d+)=(0x[0-9a-f]+)(?=\s|$)', text)
    require(len(matches) == 13 and sorted(int(i) for i, _ in matches) == list(range(13)),
            'missing/duplicate scalar report: ' + tag)
    return {int(i): int(v, 16) for i, v in matches}


def pipe_valid(v, armed):
    require(v[0] == 0 and v[1] & 15 == (15 if armed else 11) and
            not v[1] & 64 and (v[1] >> 8) == 0 and v[2] & 13 == 13,
            'display status/flags/fact mask rejected')


class Startup:
    def __init__(self, host):
        self.h = host
        self.deadline = host.now() + 120
        self.claimed = False
        self.native = False   # 844 (N1): the kernel activated the displays; this service only verifies
        self.resume = None    # 847 (N1): the steps the kernel finished before it stopped; None = the kernel did nothing
        self.displays = 2     # 850 (H1): displays the kernel's native boot activated; 1 = the DisplayPort monitor alone
        self.resume_map = {'native-open': ('hdmi',), 'native-hello': ('hdmi',), 'metal-nub': ('hdmi',), 'accelerator': ('hdmi', 'nub'), 'adopt': ('hdmi', 'nub'), 'agdc': ('hdmi', 'nub', 'adopt'), 'fbname': ('hdmi', 'nub', 'adopt', 'agdc'), 'marker': ('hdmi', 'nub', 'adopt', 'agdc', 'fbname'), 'arm': ('hdmi', 'nub', 'adopt', 'agdc', 'fbname', 'marker')}
        self.headless_created = False
        self.restarts = 0

    def limit(self):
        require(self.h.now() < self.deadline, '120-second startup deadline reached')

    def guard(self):
        self.limit()
        state, detail = self.h.session_state()
        require(state == SESSION_READY, 'session gate blocked: ' + detail + '; no next activation step')

    def helper(self, name, arg, mutate=False):
        self.limit()
        if mutate:
            self.guard()
        return self.h.helper(name, arg)

    def dp160_prehold(self, old_pid):
        # roadmap-4k160 op 3: one bounded kernel attempt while the native desktop
        # has not started (the kernel re-checks that at every step). Its result
        # never stops this login-window path: the kernel keeps HDMI adoptable
        # or retains its own barrier; there is no retry from here.
        hold = getattr(self.h, 'dp160_prehold', None)
        if not hold:
            return None
        self.guard()
        require(self.h.ws_pid() == old_pid, 'WindowServer changed before DP160 prehold')
        try:
            report = hold()
        except Exception as error:
            report = None
            self.h.log('DP160 prehold not completed; login path continues: ' + str(error))
        self.guard()
        require(self.h.ws_pid() == old_pid, 'WindowServer changed during DP160 prehold')
        return report

    def healthy_registry(self):
        s = self.h.snapshot()
        second = self.displays - 1 if self.displays in (2, 3) else 0   # 850 (H1): one display = no second-display nub and no second framebuffer; 0.1.157: three displays = two nubs, two framebuffers
        require(s['stage_ok'] and s['nub'] == 1 and s['accel'] == 1 and
                s['display_nub'] == second and s['secondary'] == second and s['ready'] == 1 and not s['auto_disarmed'],
                'GPU registry readiness/topology changed')

    def execute(self):
        # Only the read-only preflight may wait for loginwindow initialization.
        # A real session stops it immediately. The upstream 15-second WS settle
        # must fit inside this same preflight budget, before any GPU operation.
        settle_deadline = min(self.deadline - 75, self.h.now() + PREFLIGHT_WAIT_SECONDS)
        verified = False
        last_session = None
        observed_ws_pid = None
        observed_ws_since = None
        while True:
            self.limit()
            # 844 (N1): Navi48Bringup may have activated both displays inside its own start(), before WindowServer configured any
            # display. 'pending' / 'running' = wait for it (a logged-in user is fine: nothing will be restarted); 'active' = verify only.
            native_state = getattr(self.h, 'native_boot_state', None)
            native_state = native_state() if native_state else 'off'
            if native_state == 'active':
                return self.execute_native()
            if native_state in ('pending', 'running'):
                self.h.sleep(1)
                continue
            if NATIVE_ONLY:
                # RELEASE: the kernel activates the displays itself (NVRAM navi48-nativeboot=1). The old user-space activation was
                # written for one machine's monitors; it never runs here. No receipt = the boot guard does not re-arm anything.
                require(False, 'kernel native boot not active (' + native_state + '): nothing to verify')
            if native_state.startswith('failed:') and native_state[7:] in self.resume_map:
                if self.resume is None:
                    self.resume = self.resume_map[native_state[7:]]
                    self.h.log('Kernel native boot stopped at ' + native_state[7:] + '; the remaining steps run here (kernel did: ' +
                               ', '.join(self.resume) + ')')
            else:
                require(native_state == 'off', 'kernel native boot did not complete: ' + native_state)
            state, detail = self.h.session_state()
            if detail != last_session:
                self.h.log('Preflight session: ' + detail)
                last_session = detail
            require(state in (SESSION_READY, SESSION_PENDING),
                    'preflight session blocked: ' + detail)
            if state == SESSION_PENDING:
                observed_ws_pid = None
                observed_ws_since = None
            if state == SESSION_READY:
                if not verified:
                    self.h.verify_install()
                    boot = self.h.boot_id()
                    require(not self.h.attempted(boot), 'already attempted this boot')
                    verified = True
                loaded = self.h.loaded()
                s = self.h.snapshot()
                if self.resume is None:
                    require(s['nub'] == 0 and s['accel'] == 0 and s['display_nub'] == 0 and s['secondary'] == 0,
                            'unexpected existing Metal/display objects; refusing to re-adopt')
                else:   # 847: exactly the objects of the point where the kernel stopped
                    require(s['display_nub'] == 1 and s['secondary'] == 1 and s['nub'] == int('nub' in self.resume) and
                            (s['accel'] == 0 or 'nub' in self.resume),
                            'registry does not match the point where the kernel native boot stopped')
                ws_pid = self.h.ws_pid()
                if ws_pid != observed_ws_pid:
                    observed_ws_pid = ws_pid
                    observed_ws_since = self.h.now() if ws_pid else None
                    if ws_pid:
                        self.h.log('WindowServer observed; waiting 15 seconds within the 20-second preflight limit')
                ws_settled = (observed_ws_since is not None and
                              self.h.now() - observed_ws_since >= WINDOWSERVER_SETTLE_SECONDS)
                if (s['stage_ok'] and all(k in loaded for k in list(EXPECTED)[:2]) and
                        ws_pid and ws_settled and self.h.translator_ready()):
                    require(self.h.now() <= settle_deadline, '20-second preflight readiness deadline reached')
                    break
            require(self.h.now() < settle_deadline,
                    '20-second stage17/driver/login-window/translator readiness timed out; ' + detail)
            self.h.sleep(1)
        self.guard()
        self.h.claim(boot)  # O_EXCL: concurrent invocations cannot both mutate.
        self.claimed = True
        self.guard()
        self.h.ensure_off()
        self.guard()
        done = self.resume or ()   # 847
        if 'marker' not in done:
            self.h.clear_previous_headless(boot)
            require(not self.h.headless_exists(), 'unowned headless marker already exists')
        if 'com.navi48.accelprobe' not in loaded:
            self.guard()
            self.h.load_aux()
        require(all(k in self.h.loaded() for k in EXPECTED), 'required kext not loaded')

        self.guard()
        if 'hdmi' not in done:
            hdmi = self.h.prepare_hdmi(self.guard)
            require(hdmi['framebuffers'] == 2 and hdmi['instance'] == 2 and hdmi['display_index'] == 1 and
                    (hdmi['width'], hdmi['height'], hdmi['refresh_hz']) == (1920, 1080, 60),
                    'HDMI1080 preparation did not produce the expected secondary')

        if 'nub' not in done:
            pub = self.helper('n48nub', '--publish-isolated', True)
            require('publish_called=1 validated=1 state=1 ' in pub and
                    'phase=published io_result=0x00000000 close_result=0x00000000' in pub,
                    'nub publication did not validate')
        self.healthy_registry()
        if 'adopt' not in done:
            ad = scalars(self.helper('n48display', '--adopt-isolated', True), 'adopt')
            require(ad[0] == 0 and ad[1] & 13 == 13 and ad[2] != 0 and
                    ad[3] == ad[7] == ad[12] == 2 and ad[9] & 15 == 11 and not ad[9] & 64,
                    'not exactly two newly adopted, disarmed, owned display pipes')
        if 'agdc' not in done:
            ag = scalars(self.helper('n48prepare', '--agdc-isolated', True), 'agdc')
            require(ag[0] in (0, 12) and ag[1] & 3 == 3 and ag[2] != 0, 'AGDC not published/started')
        if 'fbname' not in done:
            fn = scalars(self.helper('n48prepare', '--fbname-isolated', True), 'fbname')
            require(fn[0] == 1 and fn[1] in (0, 9) and 1 <= fn[2] <= 7 and
                    fn[6] == int.from_bytes(b'AMDRDNA4', 'little'), 'framebuffer rename did not validate')
        self.healthy_registry()
        self.guard()
        if 'marker' in done:
            self.h.adopt_headless()   # 847: the kernel's marker; never removed by this service
        else:
            self.headless_created = True
            self.h.create_headless()
        ar = scalars(self.helper('n48activate', '--arm-loginwindow', True), 'action')
        require(ar[0] == 0 and ar[1] & 15 == 15 and not ar[1] & 64 and
                ar[2] == 1 and ar[5] & 13 == 13 and ar[6] != 0, 'display arm did not validate')
        pre = scalars(self.helper('n48activate', '--status'), 'action')
        stamp_output = self.helper('n48activate', '--stamps')
        stamps = scalars(stamp_output, 'action')
        m6_stamps = scalars(stamp_output, 'm6_stamps')
        pipe_valid(pre, True)
        pipe_valid(stamps, True)
        self.healthy_registry()
        self.guard()
        old_pid = self.h.ws_pid()
        require(old_pid, 'no unique WindowServer PID')
        # Optional, next-boot-only diagnostic, before the restart window opens.
        # A failed pre-handoff query keeps the existing login-window path.
        self.dp160_prehold(old_pid)
        probe = getattr(self.h, 'fan_checkpoint', None)
        if probe:
            require(probe('before-windowserver-handoff', boot, old_pid) is not False,
                    'SMU boundary observation stopped before WindowServer handoff; see fan trace')
        self.guard()
        require(self.h.ws_pid() == old_pid, 'WindowServer changed during boundary observation')
        reload_start = self.h.now()
        rw = scalars(self.helper('n48activate', '--restart-window-loginwindow', True), 'action')
        require(rw[0] == 0 and rw[1] == 1 and 0 < rw[2] <= 15000 and
                rw[7] == 1 and rw[8] == 0, 'restart window not open/armed/healthy')
        # Anchor conservatively BEFORE the helper. Its IOServiceClose/output may
        # be delayed after the kernel sampled remaining_ms.
        restart_deadline = reload_start + rw[2] / 1000.0
        self.guard()
        require(self.h.ws_pid() == old_pid, 'WindowServer changed before restart')
        self.h.remove_off()
        # Last login/PID check occurs AFTER the marker removal, immediately before
        # the only signal. A failed check restores the marker in run().
        self.guard()
        require(self.h.now() < restart_deadline and self.h.ws_pid() == old_pid,
                'restart window expired or WindowServer changed')
        self.restarts += 1
        require(self.restarts == 1, 'second restart forbidden')
        activation_started = self.h.wall_time()
        self.h.kill_ws(old_pid, restart_deadline)
        new_deadline = min(self.deadline - 30, self.h.now() + 15)
        while True:
            self.limit()
            pid = self.h.ws_pid()
            if pid and pid != old_pid:
                break
            require(self.h.now() < new_deadline, 'WindowServer did not restart within bound')
            self.h.sleep(1)
        # Read the same 30-second health window while observing it, rather
        # than start a short log reader only after the window has elapsed.
        begin_reader = getattr(self.h, 'begin_native_progress', None)
        if begin_reader:
            begin_reader(pid, activation_started)
        monitor_end = self.h.now() + 30
        self.h.log('WindowServer restarted once; user login is allowed during the 30-second health observation')
        # After publication, legacy M6 diagnostics can legitimately return
        # kIOReturnBusy. They enter the same gated user-client path as writers.
        # Observe cached registry state and PID only; require independently
        # advancing fence-qualified native presents AND hardware latches below.
        while self.h.now() < monitor_end:
            self.limit()
            require(self.h.ws_pid() == pid, 'WindowServer changed during health observation')
            self.healthy_registry()
            drain_reader = getattr(self.h, 'drain_native_progress', None)
            if drain_reader:
                drain_reader()
            self.h.sleep(min(3, monitor_end - self.h.now()))
        require(self.h.ws_pid() == pid, 'WindowServer changed at final health check')
        self.healthy_registry()
        # Native scanout deliberately skips the old CPU-copy path (reason20).
        # Verify fence-qualified native presentation and latch progress on BOTH
        # outputs. The auxiliary vblank sampler may refuse a GOP raster while
        # native presentation works; neither its timestamps nor legacy copies
        # alone prove GPU output. Missing logs remain unverified, never a PASS.
        proof = self.h.native_progress(pid, activation_started)
        self.limit()
        require(proof['valid'], 'dual native presentation unverified: ' + proof['diagnostic'])
        require(self.h.ws_pid() == pid, 'WindowServer changed while reading native presentation evidence')
        self.healthy_registry()
        self.h.log('Auxiliary vblank timing is not sampled after activation; fresh native GPU present/latch progress is verified on both outputs')
        self.h.save_receipt(boot, pid)
        # Once GPU output is independently verified, a diagnostic failure is
        # recorded without tearing down a working desktop or retrying SMU.
        if probe:
            try:
                probe('after-verified-gpu-desktop', boot, pid)
            except Exception as diagnostic_error:
                self.h.log('Fan boundary trace failed after desktop verification: ' + str(diagnostic_error))
        self.h.log('PASS: one WindowServer restart; fresh native GPU presents and latches progress on both DP and HDMI with clean GPU/refusal/watchdog counters')
        return 0

    def execute_native(self):
        # roadmap-4k160 844 (N1): the registry says Navi48,NativeBoot = active: the second display, the Metal nub, the adoption, AGDC,
        # the framebuffer name, the arm and the 'not headless' marker were all done by the kernel before WindowServer's first display
        # configuration. Nothing is published, armed or restarted here. Verify the installation, claim the boot, watch 30 seconds of
        # native presentation on both outputs, write the receipt the HDMI165 and DP160 services wait for.
        self.native = True
        self.h.log('Native boot: the kernel activated the displays before WindowServer; verification only, no restart')
        native_displays = getattr(self.h, 'native_displays', None)
        self.displays = native_displays() if native_displays else 2
        require(self.displays in (1, 2, 3), 'kernel native boot reports an unknown display count')
        if self.displays == 3:   # 0.1.157: main DisplayPort + second DisplayPort (pipe 1) + HDMI (pipe 2)
            self.h.require_hdmi = False
            self.h.log('Native boot with THREE displays (second DisplayPort display and the HDMI display): three displays in the registry; '
                       'the presentation proof is the main DisplayPort output')
        if self.displays == 1:   # 850 (H1)
            self.h.require_hdmi = False
            self.h.log('Native boot with ONE display (no HDMI display connected): the DisplayPort output alone is verified')
        native_second = getattr(self.h, 'native_second', None)
        if self.displays == 2 and native_second and native_second() == 'hdmic':   # 0.1.76: RX 9060 XT HDMI on PHY C (instance 1)
            self.h.require_hdmi = False
            self.h.log('Native boot with the HDMI monitor on PHY C (instance 1, the RX 9060 XT): two displays in the registry; '
                       'the presentation proof is the main DisplayPort output (instance 1 has no HDMI-D counter records)')
        if self.displays == 2 and native_second and native_second() == 'dp2':   # 858 (C3 M-B2)
            self.h.require_hdmi = False
            self.h.log('Native boot with a second DisplayPort display (no HDMI display): two displays in the registry; '
                       'the presentation proof is the main DisplayPort output (the second display is not measured yet)')
        self.h.verify_install()
        boot = self.h.boot_id()
        require(not self.h.attempted(boot), 'already attempted this boot')
        self.h.claim(boot)
        self.claimed = True
        self.h.adopt_headless()
        ws_deadline = self.h.now() + 30
        while True:
            self.limit()
            pid = self.h.ws_pid()
            if pid:
                break
            require(self.h.now() < ws_deadline, 'no WindowServer within 30 seconds of the native boot')
            self.h.sleep(1)
        self.healthy_registry()
        # 851 (N3): the driver's own first rate transition must be over before the presentation is measured
        boot_rates = getattr(self.h, 'boot_rates_state', None)
        if boot_rates:
            rates_deadline = self.h.now() + 40
            last_rates = None
            settle_key = None          # 863: (boot rates text, reconciler text) and when that pair last changed
            settle_since = self.h.now()
            want_state = getattr(self.h, 'dp_want_state', None)
            while True:
                self.limit()
                rates = boot_rates()
                if rates != last_rates:
                    self.h.log('Kernel boot rates: ' + rates)
                    last_rates = rates
                key = (rates, want_state() if want_state else '')
                if key != settle_key:
                    settle_key = key
                    settle_since = self.h.now()
                if rates.split(':')[0] not in ('armed', 'waiting', 'running') and self.h.now() - settle_since >= 8:
                    break
                if self.h.now() >= rates_deadline:
                    self.h.log('Kernel boot rates still not settled after 40 seconds; measuring anyway')
                    break
                self.h.sleep(1)
            require(self.h.ws_pid() == pid, 'WindowServer changed while the kernel set the rates')
            self.healthy_registry()
        started = self.h.wall_time()
        begin_reader = getattr(self.h, 'begin_native_progress', None)
        if begin_reader:
            begin_reader(pid, started)
        monitor_end = self.h.now() + 30
        while self.h.now() < monitor_end:
            self.limit()
            require(self.h.ws_pid() == pid, 'WindowServer changed during the native-boot observation')
            self.healthy_registry()
            drain_reader = getattr(self.h, 'drain_native_progress', None)
            if drain_reader:
                drain_reader()
            self.h.sleep(min(3, monitor_end - self.h.now()))
        require(self.h.ws_pid() == pid, 'WindowServer changed at the final native-boot check')
        self.healthy_registry()
        proof = self.h.native_progress(pid, started)
        self.limit()
        # 0.1.76 (RX 9060 XT tester, 28 Nov 2026): an idle screen sends no frames, so its newest counter record can be older than
        # 15 s ("stale") or a second record can be missing ("awaiting") although nothing failed; a stop there left the boot
        # unconfirmed (no app list: every application on the CPU). Read the evidence again - a fresh live read, same rules -
        # while the deadline leaves room. A malformed / reset / error verdict still stops at once.
        retries = 0
        while (not proof['valid'] and proof.get('state') in ('stale', 'awaiting') and retries < 3
               and self.h.now() < self.deadline - 30):
            retries += 1
            self.h.log('Native display evidence %s (%s): reading it again (%d of 3)' % (proof.get('state'), proof['diagnostic'], retries))
            if getattr(self.h, 'native_reader', None) is not None:
                self.h.native_reader = None      # the first reader was consumed by native_progress (finish closes it)
            require(self.h.ws_pid() == pid, 'WindowServer changed before the evidence was read again')
            self.healthy_registry()
            proof = self.h.native_progress(pid, started)
            self.limit()
        require(proof['valid'], 'dual native presentation unverified after the native boot: ' + proof['diagnostic'])
        self.h.save_receipt(boot, pid)
        self.h.log('PASS: native boot; no WindowServer restart; fresh native GPU presents and latches progress on both DP and HDMI')
        return 0

    def run(self):
        try:
            return self.execute()
        except Exception as e:
            self.h.log('STOP: ' + str(e))
            if self.claimed and not self.native:   # 844: a native boot has no kill file / marker of ours to manage
                # Containment only. Existing kernel objects are left alone, even
                # after a partial helper failure. No rollback or second restart.
                try:
                    self.h.ensure_off()
                except Exception as marker_error:
                    self.h.log('STOP MARKER FAILURE: ' + str(marker_error))
                if self.headless_created:
                    try:
                        self.h.remove_created_headless()
                    except Exception as marker_error:
                        self.h.log('HEADLESS MARKER FAILURE: ' + str(marker_error))
            return 1
        finally:
            close_reader = getattr(self.h, 'end_native_progress', None)
            if close_reader:
                try:
                    close_reader()
                except Exception as error:
                    self.h.log('Native log reader cleanup failed: ' + str(error))


def root_path(path, directory=False):
    s = path.lstat()
    require((stat.S_ISDIR(s.st_mode) if directory else stat.S_ISREG(s.st_mode)) and
            s.st_uid == 0 and not s.st_mode & 0o022, 'unsafe root-owned path: ' + str(path))
    return s


class Host:
    def __init__(self):
        self.deadline = time.monotonic() + 120
        self.headless_identity = None
        self.off_identity = None
        self.hashes = {}
        self.manifest_hash = None
        self.fan_trace = None
        self.fan_trace_initialized = False
        self.native_reader = None
        self.counter_owner, self.counter_records = None, []
        self.bootargs = []

    def fan_checkpoint(self, phase, boot, pid):
        # verify_install already checked these root-owned modules' hashes.
        # Normal boots do not import the diagnostic and perform no new query.
        if not self.fan_trace_initialized:
            self.fan_trace_initialized = True
            if not os.path.lexists(STATE / 'fan-trace-next-boot.json'):
                return None
            import fan_startup_trace
            self.fan_trace = fan_startup_trace.Trace(self, STATE, boot)
        if self.fan_trace is None:
            return None
        return self.fan_trace.checkpoint(phase, boot, pid)

    def now(self):
        return time.monotonic()

    def wall_time(self):
        return time.time()

    def sleep(self, seconds):
        time.sleep(max(0, seconds))

    def log(self, message):
        print(time.strftime('%Y-%m-%d %H:%M:%S'), message, flush=True)

    def command(self, args, timeout=12, accepted=(0,), live_stderr=False, input_text=None):
        remaining = self.deadline - self.now()
        require(remaining > 0, 'startup deadline reached')
        result = subprocess.run(args, stdout=subprocess.PIPE, stderr=None if live_stderr else subprocess.PIPE,
                                text=True, timeout=min(timeout, remaining),
                                input=input_text,
                                env={'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C'})
        require(result.returncode in accepted,
                'command failed: ' + repr(args) + ': ' + ((result.stderr or '') + result.stdout)[-1600:])
        return result.stdout

    def lookup(self, args, accepted=(0,)):
        # For questions that change nothing: a timeout is asked again (SLOW_LOOKUPS), every real answer counts at once.
        for left in reversed(range(SLOW_LOOKUPS)):
            try:
                return self.command(args, accepted=accepted)
            except subprocess.TimeoutExpired as exc:
                if not left:
                    raise
                self.log('slow observation (asked again): %s' % exc)

    def session_state(self):
        # PENDING never permits an operation. It may be waited out only before
        # claim; all later guards require exactly the same READY predicate.
        console_uid = 'unknown'
        def result(state, reason):
            return state, ('state=%s console_uid=%s reason=%s' %
                           (state, console_uid, reason))
        try:
            console = os.lstat('/dev/console')
        except OSError:
            console = None
        if console is not None:
            require(stat.S_ISCHR(console.st_mode), 'console object is not a character device')
            console_uid = console.st_uid
            if console_uid not in (0, WINDOWSERVER_UID):
                return result(SESSION_USER, 'non_system_console_owner')
            if console_uid == WINDOWSERVER_UID:
                # loginwindow can leave /dev/console owned by _windowserver.
                # Account ownership alone never proves an empty login session.
                try:
                    by_uid = pwd.getpwuid(WINDOWSERVER_UID)
                    by_name = pwd.getpwnam('_windowserver')
                except (KeyError, OSError):
                    return result(SESSION_PENDING, 'windowserver_account_unavailable')
                if (by_uid.pw_name != '_windowserver' or by_uid.pw_uid != WINDOWSERVER_UID or
                        by_name.pw_name != '_windowserver' or by_name.pw_uid != WINDOWSERVER_UID):
                    return result(SESSION_PENDING, 'windowserver_account_mismatch')
        # A failed observation is never interpreted as an empty user list.
        try:
            who = self.command(['/usr/bin/who'])
        except (OSError, subprocess.SubprocessError, Refused):
            return result(SESSION_PENDING, 'login_records_unavailable')
        if who.strip():
            return result(SESSION_USER, 'login_records_present')
        if console is None:
            return result(SESSION_PENDING, 'console_unavailable')
        # Match upstream users_ok: system-owned console plus successful empty
        # login records. ConsoleUser Name/UID are not a prerequisite: Apple's
        # SCDConsoleUser.c can publish only SessionInfo before a user logs in.
        return result(SESSION_READY, 'system_console_and_empty_login_records')

    def loginwindow(self):
        return self.session_state()[0] == SESSION_READY

    def verify_install(self):
        require(os.geteuid() == 0, 'root required')
        require(Path(__file__).absolute() == BASE / 'startup.py', 'only installed invocation is allowed')
        for p in (Path('/usr/local'), Path('/usr/local/navi48'), BASE):
            root_path(p, True)
        root_path(BASE / 'startup.py')
        root_path(BASE / 'manifest.json')
        raw_manifest = (BASE / 'manifest.json').read_bytes()
        self.manifest_hash = hashlib.sha256(raw_manifest).hexdigest()
        manifest = json.loads(raw_manifest)
        require(EXPECTED and AUX and AUX_SHA and OS_BUILD, 'release manifest incomplete (drivers / aux kext / macOS build)')
        require(manifest['os_build'] == OS_BUILD and
                self.command(['/usr/bin/sw_vers', '-buildVersion']).strip() == OS_BUILD,
                'macOS build changed since the driver was installed (' + str(OS_BUILD) + '): reinstall the driver')
        self.hashes = manifest['helpers']
        require(set(HELPERS) <= set(self.hashes) <= set(HELPERS) | set(OPTIONAL_HELPERS),
                'helper manifest is incomplete')
        require(set(manifest['package_files']) == {'startup.py', 'watcher.py', 'hdmi_stage.py', 'native_health.py',
                'com.navi48.desktop-startup.plist', 'com.navi48.desktop-watch.plist'}, 'package manifest incomplete')
        for filename, expected in manifest['package_files'].items():
            p = (Path('/Library/LaunchDaemons') if filename.endswith('.plist') else BASE) / filename
            root_path(p)
            require(hashlib.sha256(p.read_bytes()).hexdigest() == expected, 'installed package changed: ' + filename)
        for name in HELPERS + tuple(n for n in OPTIONAL_HELPERS if n in self.hashes):
            self.verify_helper(name)
        for filename, expected in manifest['installed_files'].items():
            p = Path(filename)
            root_path(p)
            require(hashlib.sha256(p.read_bytes()).hexdigest() == expected, 'installed stack changed: ' + filename)
        self.bootargs = flags = self.command(['/usr/sbin/sysctl', '-n', 'kern.bootargs']).split()
        # kernel 0.0.991: switches that are not on the boot-args line come from the driver's built-in defaults; the driver publishes
        # the value it uses for each ("Navi48,BootSwitches"). A switch written on the line is taken from the line, never from the list.
        named = {x.split('=', 1)[0] for x in flags if '=' in x}
        flags = flags + [x for x in self.boot_switches() if '=' in x and x.split('=', 1)[0] not in named]
        # rc4l (24 Nov 2026): a tester card's "Step 4: desktop" turns these switches on INSIDE the driver for that one boot (no boot-args;
        # the driver says so with Navi48,TesterDesktop, as apps2.py already reads since rc4k). rc4k stopped here on every Step 4 boot
        # ("required boot argument missing/duplicated: navi48-stage=17"): no receipt, so the apps service never gave an application the
        # GPU. On such a boot an ABSENT switch is accepted (the one-display test: disp2 / dmubcmd / fb2 are second-display switches);
        # a switch that IS on the boot-args line must still have its proven value, once.
        tester = '"Navi48,TesterDesktop" = "armed for this boot"' in self.registry('Navi48Bringup')
        if tester:
            self.log('Tester step 4 (Navi48,TesterDesktop): the driver set its switches for this boot; absent boot arguments are accepted')
        for flag in ('navi48-stage=17', 'navi48-native=1', 'navi48-metal=1',
                     'navi48-metal-ws=1', 'navi48-metal-disp=1', 'navi48-disp2=1',
                     'navi48-dmubcmd=1', 'navi48-fb2=1', 'navi48-m6=1', 'navi48-m6flip=1'):
            key = flag.split('=')[0] + '='
            present = [x for x in flags if x.startswith(key)]
            if tester and not present:
                continue
            require(present == [flag], 'required boot argument missing/duplicated: ' + flag)

    def boot_switches(self):
        # "Navi48,BootSwitches" of the bring-up kext (0.0.991+): "name=value name=value ..."; empty for older kernels
        out = self.lookup(['/usr/sbin/ioreg', '-r', '-c', 'Navi48Bringup', '-d', '1', '-w', '0'], accepted=(0, 1))
        m = re.search(r'"Navi48,BootSwitches" = "([^"]*)"', out)
        return m.group(1).split() if m else []

    def verify_helper(self, name):
        require(name in HELPERS or (name in OPTIONAL_HELPERS and name in self.hashes), 'unknown helper')
        p = BASE / name
        s = root_path(p)
        require(s.st_mode & 0o111 and re.fullmatch('[0-9a-f]{64}', self.hashes[name]) and
                hashlib.sha256(p.read_bytes()).hexdigest() == self.hashes[name], 'helper identity changed: ' + name)

    def dp160_prehold(self):
        # Opt-in twice: the manifest must pin the client AND the kernel's own
        # boot argument must be present exactly once. Otherwise nothing runs.
        if 'dp160hold' not in self.hashes:
            return None
        if [x for x in self.bootargs if x.startswith('navi48-dp160-prehold=')] != [DP160_PREHOLD_FLAG]:
            return None
        self.verify_helper('dp160hold')
        self.log('helper dp160hold prehold')
        out = self.command([str(BASE / 'dp160hold'), 'prehold'], DP160_PREHOLD_TIMEOUT,
                           accepted=(0, 1), live_stderr=True)
        self.log(out)
        report = json.loads(out)
        require(isinstance(report, dict) and report.get('tool') == 'dp160hold' and report.get('op') == 3,
                'unexpected dp160hold report')
        self.log('DP160 prehold result %s phase %s first %s lease %s' %
                 (report.get('result'), report.get('phase'), report.get('first_phase'), report.get('lease')))
        return report

    def translator_ready(self):
        translator = self.command(['/bin/launchctl', 'print', 'system/com.navi48.translate'], accepted=(0, 3, 113))
        return bool(re.search(r'^\s*state = running\s*$', translator, re.M) and
                    re.search(r'^\s*pid = [1-9][0-9]*\s*$', translator, re.M))

    def helper(self, name, arg):
        require(name != 'navi48test', 'HDMI CLI is callable only through the HDMI stage allowlist')
        self.verify_helper(name)
        self.log('helper ' + name + ' ' + arg)
        # The helper flushes BEGIN/END kernel-call traces to stderr. Preserve
        # them immediately in launchd's log even if a later call hangs the host.
        out = self.command([str(BASE / name), arg, '--hdmi1080'], 20, live_stderr=True)
        self.log(out)
        return out

    def prepare_hdmi(self, guard):
        # This module's root-owned bytes were checked by verify_install before
        # the one-boot claim. Its only hardware commands use the pinned CLI.
        import hdmi_stage
        return hdmi_stage.prepare(self, guard)

    def begin_native_progress(self, pid, since):
        require(self.native_reader is None, 'native log reader already started')
        from native_counter_reader import CounterReader
        self.native_reader = CounterReader(pid, since, self.deadline)

    def drain_native_progress(self):
        if self.native_reader:
            self.native_reader.drain()

    def end_native_progress(self):
        if self.native_reader:
            self.native_reader.close()

    def counter_evidence(self, raw, pid, since):
        # A second read continues the first one: a reader that started late on a busy Mac brings one record, and two reads with one
        # record each are the two records assess() asks for. It still checks PID, time window, order, age and error counters of all.
        if self.counter_owner != (pid, since):
            self.counter_owner, self.counter_records = (pid, since), []
        self.counter_records = self.counter_records + counter_stream_records(raw)
        return self.counter_records

    def native_progress(self, pid, since):
        if self.native_reader is not None:
            reader = self.native_reader
            require(reader.pid == pid and reader.since == since, 'native reader owner changed')
            raw = reader.finish()
            require(self.now() < self.deadline, 'startup deadline reached')
            import native_health
            result = native_health.assess(self.counter_evidence(raw, pid, since), pid, since,
                                          self.wall_time(), require_hdmi=getattr(self, 'require_hdmi', True))
            result['reader_timed_out'] = reader.timed_out
            result['reader_retried'] = False
            result['reader_overlapped_health_window'] = True
            self.log('Native display evidence: ' + json.dumps(result, sort_keys=True))
            return result
        require(type(pid) is int and pid > 0, 'invalid WindowServer PID')
        import native_health
        predicate = ('processIdentifier == %d AND eventMessage CONTAINS "Navi48Metal:" '
                     'AND eventMessage CONTAINS "counters: presents"') % pid
        # Historical log-show timed out on a healthy713 boot. Counter records
        # are emitted every10s, so a22s live read covers two complete samples
        # without scanning the archive. The120s total deadline still applies.
        command = ['/usr/bin/log', 'stream', '--style', 'ndjson', '--level', 'debug',
                   '--predicate', predicate, '--timeout', '22']
        timed_out = False
        try:
            raw = self.command(command, timeout=27)
        except subprocess.TimeoutExpired as exc:
            # subprocess.run has stopped and reaped the reader. Its timeout
            # does not invalidate complete counter records already received.
            # Do not retry, extend the startup deadline, or accept an incomplete
            # JSON line. PID, freshness, both outputs and error counters still
            # have to pass the ordinary assessment below and the caller's
            # final identity/registry checks before any success receipt.
            require(exc.cmd == command, 'unexpected native-progress timeout command')
            require(self.now() < self.deadline, 'startup deadline reached')
            payload = exc.output
            require(isinstance(payload, (str, bytes)) and 0 < len(payload) <= 1024 * 1024,
                    'counter reader timed out without bounded evidence')
            require(not exc.stderr, 'counter reader timed out with stderr diagnostics')
            raw = payload.decode('utf-8', errors='strict') if isinstance(payload, bytes) else payload
            timed_out = True
        records = self.counter_evidence(raw, pid, since)
        result = native_health.assess(records, pid, since, self.wall_time(), require_hdmi=getattr(self, 'require_hdmi', True))
        result['reader_timed_out'] = timed_out
        result['reader_retried'] = False
        self.log('Native display evidence: ' + json.dumps(result, sort_keys=True))
        return result

    def boot_id(self):
        b = self.command(['/usr/sbin/sysctl', '-n', 'kern.bootsessionuuid']).strip().upper()
        require(re.fullmatch('[0-9A-F]{8}(?:-[0-9A-F]{4}){3}-[0-9A-F]{12}', b), 'invalid boot UUID')
        return b

    def attempted(self, boot):
        return (STATE / boot).exists()

    def claim(self, boot):
        parent = STATE.parent
        parent.mkdir(mode=0o700, exist_ok=True)
        root_path(parent, True)
        STATE.mkdir(mode=0o700, exist_ok=True)
        root_path(STATE, True)
        fd = os.open(STATE / boot, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
        with os.fdopen(fd, 'w') as f:
            f.write('single activation attempt started\n')
            f.flush()
            os.fsync(f.fileno())

    def loaded(self):
        text = self.command(['/usr/bin/kmutil', 'showloaded', '--list-only'])
        found = set()
        for identifier, (version, uuid) in EXPECTED.items():
            lines = [line for line in text.splitlines() if identifier + ' ' in line]
            if lines:
                require(len(lines) == 1 and '(' + version + ')' in lines[0] and uuid in lines[0],
                        'loaded identity mismatch: ' + identifier)
                found.add(identifier)
        return found

    def registry(self, cls):
        return self.lookup(['/usr/sbin/ioreg', '-r', '-c', cls, '-d1', '-l', '-w0'])

    def snapshot(self):
        b = self.registry('Navi48Bringup')
        n = self.registry('Navi48MetalNub')
        a = self.registry('Navi48Accelerator')
        d = self.registry('Navi48DisplayNub')
        f = self.registry('Navi48Framebuffer')
        # 0.0.982 / Navi48Accel 0.0.15: OBJECTS, not lines. `ioreg -r -c` walks the IOService plane and prints an entry once per
        # PARENT; the accelerator has two (the GPU's IOPCIDevice first, the Metal nub second), so its one object came out as two
        # lines and "accel == 1" failed on a healthy registry. Every root line carries the entry's registry ID: count distinct IDs.
        # A root line without an ID (never seen) counts as its own object, so nothing is ever under-counted.
        def count(s):
            roots = re.findall(r'^\+-o [^\n]*', s, re.M)
            ids = [m.group(1) if m else None for m in (re.search(r'\bid (0x[0-9a-f]+)', r) for r in roots)]
            return len({i for i in ids if i is not None}) + sum(1 for i in ids if i is None)
        number = lambda s, key: re.findall(r'"' + re.escape(key) + r'" = (\d+)', s)
        stage = number(b, 'Navi48,StageReached')
        result = number(b, 'Navi48,StageResult')
        ready = number(n, 'Navi48,Ready')
        s1b = re.findall(r'"Navi48,NativeS1b" = "([^"]*)"', b)
        return {'stage_ok': count(b) == 1 and len(stage) == len(result) == len(s1b) == 1 and
                int(stage[0]) >= 17 and int(result[0]) == 0 and s1b[0].startswith('POSITIVE PASS') and
                'HUNG' not in s1b[0] and 'STOP LATCHED' not in s1b[0],
                'nub': count(n), 'accel': count(a), 'display_nub': count(d), 'secondary': count(f),
                'ready': int(ready[0]) if len(ready) == 1 else None,
                'auto_disarmed': number(n, 'Navi48,AutoDisarmed') not in ([], ['0'])}

    def ws_pid(self):
        out = self.lookup(['/usr/bin/pgrep', '-x', 'WindowServer'], accepted=(0, 1)).split()
        require(len(out) <= 1 and all(p.isdecimal() for p in out), 'ambiguous WindowServer process')
        return int(out[0]) if out else None

    def load_aux(self):
        p = AUX / 'Contents/MacOS/Navi48Accel'
        root_path(p)
        require(hashlib.sha256(p.read_bytes()).hexdigest() == AUX_SHA, 'auxiliary binary changed')
        self.command(['/usr/bin/kmutil', 'load', '--load-style', 'start-only', '--bundle-path', str(AUX)], 20)

    def headless_exists(self):
        return os.path.lexists(HEADLESS)

    def ensure_off(self):
        try:
            fd = os.open(OFF, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o644)
        except FileExistsError:
            s = root_path(OFF)
        else:
            with os.fdopen(fd, 'w') as f:
                os.fchmod(f.fileno(), 0o644)
                f.write('Cobalt desktop startup admission guard\n')
                f.flush()
                os.fsync(f.fileno())
            s = root_path(OFF)
        self.off_identity = (s.st_dev, s.st_ino)

    def native_boot_state(self):
        # 844 (N1), read-only: Navi48Bringup's Navi48,NativeBoot property. Absent (an older kext) = off.
        # rc4k: launchd starts this service BEFORE the OpenCore-injected driver has even probed (VM, 19 Nov: launchd at serial
        # line 681, Navi48Bringup's probe at 1498): with no Navi48Bringup in the registry yet the answer was "off" and the
        # service stopped at once, so no receipt was written and the apps service never gave any application the GPU.
        # No driver object yet = "pending" for up to DRIVER_WAIT_S after this service started; the property itself still decides.
        # 4 Dec 2026 (kernel 0.1.116's first boot; the guard's log has 10 receipt-less boots in 461, how many of them were this is not known): the object is in the registry from its
        # attach, but start() writes "pending" only about a second later. A sample inside that second saw "object, no property",
        # answered "off" and the service stopped 7 s after the boot: no receipt, the guard could not verify a boot that was fine.
        # So an absent property is "pending" for DRIVER_WAIT_S too, with or without the object. A kext that never writes the
        # property (older than 844, safe boot, switch off) is "off" DRIVER_WAIT_S later than before; nothing else changes.
        try:
            reg = self.registry('Navi48Bringup')
        except (OSError, subprocess.SubprocessError, Refused):
            reg = ''
        found = re.findall(r'"Navi48,NativeBoot" = "([^"]*)"', reg)
        if len(found) == 1:
            return found[0]
        if len(found) == 0 and time.monotonic() - SERVICE_T0 < DRIVER_WAIT_S:
            return 'pending'
        return 'off'

    def dp_want_state(self):
        # 863, read-only: Navi48Bringup's Navi48,DpWant (the rate reconciler's last line). Absent = ''.
        found = re.findall(r'"Navi48,DpWant" = "([^"]*)"', self.registry('Navi48Bringup'))
        return found[0] if len(found) == 1 else ''

    def boot_rates_state(self):
        # 851 (N3), read-only: Navi48Bringup's Navi48,BootRates. Absent (a kext before 851) = off.
        found = re.findall(r'"Navi48,BootRates" = "([^"]*)"', self.registry('Navi48Bringup'))
        return found[0] if len(found) == 1 else 'off'

    def native_second(self):
        # 858 (C3 M-B2), read-only: Navi48Bringup's Navi48,NativeBootSecond ("hdmi" | "dp2" | "none"). Absent (a kext before 858) = None.
        found = re.findall(r'"Navi48,NativeBootSecond" = "([^"]*)"', self.registry('Navi48Bringup'))
        return found[0] if len(found) == 1 else None

    def native_displays(self):
        # 850 (H1), read-only: Navi48Bringup's Navi48,NativeBootDisplays. Absent (a kext before 850) = 2, the only case it knew.
        found = re.findall(r'"Navi48,NativeBootDisplays" = (\d+)', self.registry('Navi48Bringup'))
        return int(found[0]) if len(found) == 1 else 2

    def adopt_headless(self):
        # 844 (N1): the marker was created by the kernel (root, 0644); its identity is what the success receipt records.
        s = root_path(HEADLESS)
        self.headless_identity = (s.st_dev, s.st_ino)

    def create_headless(self):
        fd = os.open(HEADLESS, os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o644)
        try:
            os.fchmod(fd, 0o644)
            s = os.fstat(fd)
            self.headless_identity = (s.st_dev, s.st_ino)
            os.fsync(fd)
        finally:
            os.close(fd)

    def remove_off(self):
        s = root_path(OFF)
        require((s.st_dev, s.st_ino) == self.off_identity, 'suppression marker changed')
        OFF.unlink()

    def remove_created_headless(self):
        s = root_path(HEADLESS)
        require(self.headless_identity and (s.st_dev, s.st_ino) == self.headless_identity,
                'headless marker changed; refusing unlink')
        HEADLESS.unlink()

    def clear_previous_headless(self, boot):
        if not self.headless_exists():
            return
        p = STATE / 'receipt.json'
        root_path(STATE, True)
        root_path(p)
        r = json.loads(p.read_text())
        require(set(r) == {'boot_id', 'ws_pid', 'headless_dev', 'headless_ino', 'helper_manifest_sha256'} and
                r['boot_id'] != boot and re.fullmatch('[0-9A-F]{8}(?:-[0-9A-F]{4}){3}-[0-9A-F]{12}', r['boot_id']) and
                r['helper_manifest_sha256'] == self.manifest_hash and
                all(type(r[k]) is int and r[k] > 0 for k in ('ws_pid', 'headless_dev', 'headless_ino')),
                'existing headless marker has no trusted earlier-boot receipt')
        s = root_path(HEADLESS)
        require((s.st_dev, s.st_ino) == (r['headless_dev'], r['headless_ino']),
                'old receipt does not own current headless marker')
        HEADLESS.unlink()
        self.log('Removed this package\'s recorded headless marker from an earlier boot')

    def save_receipt(self, boot, pid):
        s = root_path(HEADLESS)
        require(self.headless_identity == (s.st_dev, s.st_ino), 'headless marker changed before success receipt')
        r = {'boot_id': boot, 'ws_pid': pid, 'headless_dev': s.st_dev, 'headless_ino': s.st_ino,
             'helper_manifest_sha256': self.manifest_hash}
        root_path(STATE, True)
        target = STATE / 'receipt.json'
        if os.path.lexists(target):
            root_path(target)
        fd, name = tempfile.mkstemp(prefix='.receipt-', dir=STATE)
        try:
            with os.fdopen(fd, 'w') as f:
                json.dump(r, f, sort_keys=True)
                f.write('\n')
                f.flush()
                os.fsync(f.fileno())
            os.replace(name, target)
        finally:
            if os.path.exists(name):
                os.unlink(name)

    def kill_ws(self, pid, restart_deadline):
        # Narrow final recheck. A login can still race separate OS calls; no
        # synchronous loginwindow/session lock is exposed by these tools.
        require(self.loginwindow() and self.ws_pid() == pid, 'login/PID changed before signal')
        name = self.command(['/bin/ps', '-p', str(pid), '-o', 'comm=']).strip()
        require(name == 'WindowServer' or name.endswith('/WindowServer'), 'PID is not WindowServer')
        require(self.loginwindow(), 'login appeared immediately before signal')
        require(self.now() < restart_deadline, 'restart window expired during final identity checks')
        os.kill(pid, signal.SIGKILL)


def main():
    require(sys.argv[1:] == ['--run'], 'only --run is supported; use test_startup.py for mocks')
    def timeout_handler(_signum, _frame):
        raise Refused('120-second process deadline reached')
    signal.signal(signal.SIGALRM, timeout_handler)
    signal.signal(signal.SIGTERM, timeout_handler)
    signal.signal(signal.SIGINT, timeout_handler)
    signal.alarm(120)
    try:
        return Startup(Host()).run()
    finally:
        signal.alarm(0)


if __name__ == '__main__':
    sys.exit(main())
