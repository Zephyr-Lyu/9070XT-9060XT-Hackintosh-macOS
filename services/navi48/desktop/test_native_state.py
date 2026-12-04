# native_boot_state(): what one registry sample answers (4 Dec 2026: "object, no property" was "off" and stopped the service 7 s after the boot).
# usage: python3 -I -B test_native_state.py <dir of startup.py>
import sys, importlib.util
spec = importlib.util.spec_from_file_location("startup", sys.argv[1] + "/startup.py"); st = importlib.util.module_from_spec(spec); spec.loader.exec_module(st)
cls = next(c for c in vars(st).values() if isinstance(c, type) and 'native_boot_state' in vars(c))
OBJ = '+-o Navi48Bringup  <class Navi48Bringup, id 0x100000527, registered, matched, active, busy 0>\n    {\n'
def ask(reg, age, fail=None):
    h = cls.__new__(cls)
    def registry(name):
        if fail: raise fail
        return reg
    h.registry = registry
    st.SERVICE_T0 = st.time.monotonic() - age
    return h.native_boot_state()
bad = 0
def check(got, want, what):
    global bad
    if got != want: bad += 1; print("FAIL", what, got, want)
W = st.DRIVER_WAIT_S
for v in ('pending', 'running', 'active', 'off', 'failed:framebuffer', 'failed:needs-native'):
    for age in (0, 5, W - 1, W + 1, 1000):
        check(ask(OBJ + '      "Navi48,NativeBoot" = "%s"\n    }\n' % v, age), v, 'property decides ' + v)
for age in (0, 1, 7, W - 1):
    check(ask('', age), 'pending', 'no object, early')
    check(ask(OBJ + '      "IOClass" = "Navi48Bringup"\n    }\n', age), 'pending', 'object without the property, early (the 7 s case)')
    check(ask('', age, OSError()), 'pending', 'registry unreadable, early')
for age in (W + 1, 1000):
    check(ask('', age), 'off', 'no object, late')
    check(ask(OBJ + '    }\n', age), 'off', 'object without the property, late')
two = OBJ + '      "Navi48,NativeBoot" = "active"\n    }\n' + OBJ + '      "Navi48,NativeBoot" = "pending"\n    }\n'
for age in (0, W + 1): check(ask(two, age), 'off', 'two objects: unclear = off')
print("native state:", "0 failed" if not bad else "%d FAILED" % bad); sys.exit(1 if bad else 0)
