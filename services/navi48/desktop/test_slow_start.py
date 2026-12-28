# A start on a busy Mac: slow process lookups, and counter records spread over two reads.
# usage: python3 -I -B test_slow_start.py <dir of startup.py>
import datetime, importlib.util, json, subprocess, sys
sys.path.insert(0, sys.argv[1])
spec = importlib.util.spec_from_file_location("startup", sys.argv[1] + "/startup.py"); st = importlib.util.module_from_spec(spec); spec.loader.exec_module(st)
bad = 0
def check(got, want, what):
    global bad
    if got != want: bad += 1; print("FAIL", what, "got", got, "want", want)

def host():
    h = st.Host(); h.log = lambda m: None; h.require_hdmi = False
    return h

# 1. the lookup: a timeout is asked again, every real answer counts at once
def lookup(answers):
    h, asked = host(), []
    def command(args, **kw):
        asked.append(args); a = answers[len(asked) - 1]
        if a is None: raise subprocess.TimeoutExpired(args, 12)
        return a
    h.command = command
    try: return h.ws_pid(), len(asked)
    except subprocess.TimeoutExpired: return "timeout", len(asked)
    except RuntimeError as e: return str(e), len(asked)
check(lookup(["162\n"]), (162, 1), "normal")
check(lookup([None, "162\n"]), (162, 2), "one slow lookup")
check(lookup([None, None, "162\n"]), (162, 3), "two slow lookups")
check(lookup([None, None, None, "162\n"]), ("timeout", 3), "always slow stops")
check(lookup([None, "163\n"]), (163, 2), "another PID is reported")
check(lookup([""]), (None, 1), "no WindowServer is reported")
check(lookup(["162\n170\n"])[1], 1, "two PIDs are not asked again")

# 2. the driver's registry entries: the same rule, for each of the five reads of one health check
def registry(slow, fails="", again=1):   # the class whose first `again` reads time out, the class whose read fails; returns the snapshot or the error, and the reads
    h, asked = host(), []
    def command(args, **kw):
        cls = args[args.index("-c") + 1]; asked.append(cls)
        if cls == slow and asked.count(cls) <= again: raise subprocess.TimeoutExpired(args, 12)
        st.require(cls != fails, "command failed: " + cls)
        return "+-o %s  <class %s, id 0x100000%d00, registered>\n" % (cls, cls, len(cls))
    h.command = command
    try: s = h.snapshot(); return [s[k] for k in ("nub", "accel", "display_nub", "secondary")], len(asked)
    except subprocess.TimeoutExpired: return "timeout", len(asked)
    except RuntimeError as e: return str(e), len(asked)
check(registry(None), ([1, 1, 1, 1], 5), "a normal health check")
for cls in ("Navi48Bringup", "Navi48MetalNub", "Navi48Accelerator", "Navi48DisplayNub", "Navi48Framebuffer"):
    check(registry(cls), ([1, 1, 1, 1], 6), "one slow read of " + cls)
check(registry("Navi48DisplayNub", again=2), ([1, 1, 1, 1], 7), "two slow reads")
check(registry("Navi48DisplayNub", again=3), ("timeout", 6), "a read that is always slow stops")
check(registry(None, "Navi48MetalNub"), ("command failed: Navi48MetalNub", 2), "a read that fails is not asked again")
h, asked = host(), []
def switches(args, **kw):
    asked.append(args)
    if len(asked) == 1: raise subprocess.TimeoutExpired(args, 12)
    return '"Navi48,BootSwitches" = "a=1 b=2"\n'
h.command = switches
try: got = h.boot_switches()
except subprocess.TimeoutExpired: got = "timeout"
check((got, len(asked)), (["a=1", "b=2"], 2), "one slow read of the boot switches")

# 3. the startup deadline does not move: every lookup is slow, the clock runs, and the last one ends with the deadline
def clock(deadline):
    h, t = host(), [0.0]
    h.deadline = deadline; h.now = lambda: t[0]
    def run(args, timeout=None, **kw):
        t[0] += timeout; raise subprocess.TimeoutExpired(args, timeout)
    real, st.subprocess.run = st.subprocess.run, run
    try: h.registry("Navi48DisplayNub"); return "answer", t[0]
    except subprocess.TimeoutExpired: return "timeout", t[0]
    except RuntimeError as e: return str(e), t[0]
    finally: st.subprocess.run = real
check(clock(120), ("timeout", 36.0), "three slow lookups")
check(clock(30), ("timeout", 30), "the last lookup ends with the deadline")
check(clock(20), ("startup deadline reached", 20), "no lookup after the deadline")

# 4. the evidence: records of two reads are judged together, by the unchanged rules
T0 = 1798341266.0
def rec(t, n, pid=162, fail=0):
    m = ("Navi48Metal: scanout: counters: presents %d (kernel presents %d) latched %d replaced 0 repeats 0 refused 0 watchdog_restores 0 drops 0 "
         "gpu_fail %d stale_skipped 0 superseded_skipped 0 multi_disp_cbs 0 inflight 0 display_surfaces 3 hold off H 0 held 0 held_superseded 0 "
         "held_presented 0 hold_total_ms 0.0 hold_mean_ms 0.000 image_source_copies 0") % (n, n, n, fail)
    ts = datetime.datetime.fromtimestamp(T0 + t, datetime.timezone.utc).strftime("%Y-%m-%d %H:%M:%S.%f+0000")
    return json.dumps({"processID": pid, "timestamp": ts, "eventMessage": m})
def reads(*parts):   # each part: (seconds after the start of the observation, records); returns the state after each read
    h, out = host(), []
    for now, records in parts:
        h.command = lambda args, **kw: "\n".join(records) + "\n"
        h.wall_time = lambda: T0 + now
        out.append(h.native_progress(162, T0)["state"])
    return out
check(reads((36, [rec(20, 400), rec(31, 900)])), ["progress"], "two records in one read")
check(reads((36, [rec(31, 400)]), (61, [rec(53, 900)])), ["awaiting", "progress"], "one record in each read")
check(reads((36, [rec(31, 400)]), (61, [rec(31, 400)])), ["awaiting", "awaiting"], "the same record twice is one record")
check(reads((36, [rec(31, 400)]), (61, [rec(53, 400)])), ["awaiting", "awaiting"], "no progress is no proof")
check(reads((36, [rec(31, 400)]), (80, [rec(53, 900)])), ["awaiting", "stale"], "an old record stays stale")
check(reads((36, [rec(31, 400)]), (61, [rec(53, 900, fail=1)])), ["awaiting", "error"], "a GPU failure still counts")
check(reads((36, [rec(31, 900)]), (61, [rec(53, 400)])), ["awaiting", "reset"], "counters that went back still count")
check(reads((36, [rec(31, 400, pid=99)]), (61, [rec(53, 900)])), ["awaiting", "awaiting"], "another process is no proof")
h = host(); h.wall_time = lambda: T0 + 61; h.command = lambda args, **kw: rec(31, 400) + "\n"; h.native_progress(162, T0)
h.command = lambda args, **kw: rec(53, 900, pid=163) + "\n"
check(h.native_progress(163, T0)["state"], "awaiting", "records of another WindowServer are dropped")
print("slow start:", "0 failed" if not bad else "%d FAILED" % bad); sys.exit(1 if bad else 0)
