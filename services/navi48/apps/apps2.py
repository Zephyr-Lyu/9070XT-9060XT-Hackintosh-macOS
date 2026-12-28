#!/usr/local/navi48/python/bin/python3
"""roadmap-4k160 apps2: application Metal, permanent (boot arguments navi48-apps=1 navi48-multisession=1 + a boot-time allow-list).
apps3 (2026-11-10, C3): the same service; its config now ALSO switches hardware interrupts on (navi48-interrupts=0 -> 1, tried for one
boot at 17:00 with package-irq1). The safety net below covers both: a boot that goes down reverts to the original config (no application
arguments, interrupts off). The previous apps2 config (plan previous_after_sha256) is recognised as ours: --apply moves it to the new one.
apps4 (2026-11-11, C5 / K4c): the same service; its config now ALSO carries navi48-userq=3 (every application session on its own MES
user queue; tried for one boot at 02:32 with package-userq3 and kext 0.0.822). The apps2 and apps3 configs are both recognised as ours.
The safety net is unchanged: a boot that goes down reverts to the ORIGINAL config, which also takes the user queues away. --apply
refuses while a one-boot trial guard (package-irq1 / userq1..3) is still armed: its guard would write its own config over this one.

Changes: the boot-args string of EFI/OC/config.plist, and one userland service. No kext, no restart, no EFI backup.
  --apply         install the service and write the config with the two arguments (effective from the next boot)
  --rollback      write the original config back and remove the service
  --allow NAME    add an application (its executable's name) to the list; applied now if the arguments are active
  --deny NAME     remove it, and keep the automatic discovery from adding it again
  --ident on|off|strict   the identity check of applications (apps10; default on)
  --auto on|off   automatic discovery: every application installed in the folders of roots.txt (default /Applications,
                  ~/Applications, ~/Downloads, ~/Desktop, Steam's games, other volumes' top level) is added by itself, at boot and about a second after being installed
  --status        read-only report
  --run           (launchd, every boot) the service:
     1. safety net: if an earlier boot with the arguments went down before its desktop was confirmed (freeze, reset,
        forced restart), or the desktop's WindowServer dies right after it was confirmed, the ORIGINAL config is written
        back and the service switches itself off. `--apply` turns everything on again.
     2. once the desktop of this boot is confirmed (apps5: no longer after the 165 / 160 Hz steps): add every name of the list to the kernel.
     3. then it stays running and adds the applications that get installed later (automatic discovery, if on).
The same file is the installer (run from the package) and the installed service (/usr/local/navi48/apps/apps2.py).
apps6 (17 Nov, asked for: detect the graphics card and the codec support automatically):
  - bare tools inside an application (VideoProc's Contents/Frameworks/ffmpeg, a game's real binary next to a launcher script) are added when
    the tool itself, or a library of the same bundle it loads, links Metal / VideoToolbox / OpenGL (Mach-O load commands, read-only);
    at most TOOLS_PER_APP per application, after all main executables and helpers, never updater / crash / installer names
  - the install folders are watched with kqueue: a new or replaced application is on the kernel's list about a second after it lands
    (then re-read every second for a minute while it settles), so an application opened right after it is installed gets the GPU;
    the full scan still runs every SCAN_PERIOD_S as a fallback
  - hardware video codecs need nothing extra: VideoToolbox picks its hardware encoder / decoder IN the application's process from the Metal
    device; a process the kernel refuses has no device, so VT reports no hardware codec (-12908). Allow-listed -> GPU and codecs together.
  - the config pair follows the user's AMFI change (plan.json, stage apps6).
apps7 (2 Dec 2026, kernel 0.1.92; a tester Mac with 250+ applications filled the 128-entry table alphabetically at "NewFileMenuLite", so
browsers' GPU helpers, Safari, RDNA4Control, After Effects ... were refused and drew in software):
  - the kernel table holds 1024 names (0.1.92); the limit is still the size the driver reports (`n48appallow list`: "... of N")
  - what goes to the kernel is ordered by PRIORITY, not by the alphabet (see effective): (a) allow.txt in its own order (--allow puts a
    new name first), (b) discovered GPU helpers / browsers / video services / RDNA4 apps, (c) the other discovered names; (b) and (c)
    alphabetical. The service logs the names in that order, and the boot guard's early NVRAM list (nb/applist.py, 128 keys) is its head
  - automatic discovery skips obvious non-GPU utilities by name (NON_GPU); a name in allow.txt is never skipped
apps8 (5 Dec 2026; a tester's Logic Pro was refused by the driver on every launch, and the development Mac's service had been off for a
day without anyone noticing):
  - RELEASE: the safety net no longer switches the service off for good. It has no config to write back in a release, and the early NVRAM
    list admits the head of the list from the start of every boot anyway, so "disabled" only meant that applications installed later, or
    beyond the early list, were refused silently until someone reinstalled. A boot that went down before its desktop was confirmed is now
    closed and logged, and the list is applied as usual; a disabled.json left by an older version is lifted at the next boot
    (status "re_enabled" in the log). A WindowServer that changes right after the desktop was confirmed still costs THIS boot's list only.
    The boot guard and the kernel's strike table are what protect a boot from a bad application, not this service.
  - roots: + /Volumes/*/Applications (App Store applications installed on another disk)
apps10 (11 Dec 2026, kernel 0.1.165; SECURITY.md: "applications are told apart by name, not by signature" - a test program built under
the name "Chess" was admitted):
  - the kernel now also checks WHICH program opens (kernel/navi48-bringup/src/amd/native_appident_pure.h), against identity pins this
    service sends: the signature's team of every discovered application that has one, the bundle folder of one that has none (ad-hoc
    signed or unsigned), a path line of allow.txt, and - only for a name YOU added to allow.txt that is found nowhere - the name alone.
    Programs of the sealed system volume need no pin. The pins go straight to the driver (accel action 104, operations 5..7: ctypes on
    IOKit; n48appallow does not know them); an older driver answers BadArgument and nothing changes.
  - --ident on|off|strict: off = the kernel is disarmed and told nothing (0.1.164's behaviour: the name decides); strict = no name-only
    pins and no path pins from the automatic discovery (only signed applications, system programs and allow.txt path lines)
  - --allow /absolute/path (an .app, a folder or one executable) adds a path line to allow.txt: that place is pinned"""
from pathlib import Path
import hashlib, json, os, plistlib, re, select, signal, stat, struct, subprocess, sys, tempfile, time

HERE = Path(__file__).resolve().parent
PLAN_SHA = 'ca6a9b4a2e566000af6b3151282191ee905d2621c28d18c794a5ad7142e522bf'   # RELEASE: the generic plan.json (no EFI identity, no config pair)
BASE = Path('/usr/local/navi48/apps')
DAEMONS = Path('/Library/LaunchDaemons')
PLIST = 'com.navi48.apps.plist'
SERVICE = 'system/com.navi48.apps'
MOUNT = Path('/Volumes/EFI')   # RELEASE: config mode is refused (the installer owns config.plist); never used
CONFIG = 'EFI/OC/config.plist'
SUPPORT = Path('/Library/Application Support/Navi48')
ENV = {'PATH': '/usr/bin:/bin:/usr/sbin:/sbin', 'LANG': 'C', 'PYTHONDONTWRITEBYTECODE': '1'}
INSTALLED = {'apps2.py': 0o644, 'plan.json': 0o644, 'n48appallow': 0o755, 'config.before.plist': 0o600, 'config.after.plist': 0o600}
BOOT_SERVICES = ('com.navi48.desktop-startup', 'com.navi48.hdmi165', 'com.navi48.dp160')
NAME_RE = r'[^\x00-\x1f\x7f/#]{1,64}'
HEALTH_WAIT_S, CONFIRM_S, QUIET_WAIT_S = 300, 60, 6 * 3600
KERNEL_MAX = 128              # the driver's allow-list size when it cannot be asked (native_g4_pure.h kMaxEntries: 32 up to 0.0.920, 128 from 0.0.921,
                              # 1024 from 0.1.92; every public release has at least 128)
KERNEL_ASK_MAX = 4096         # apps5 (15 Nov): the size the driver reports (`n48appallow list`: "... of N") is used, bounded by this (0.1.92 reports 1024).
                              # The tool prints only the first pages of the list, but its header line carries the kernel's own count and size of the
                              # WHOLE table (verb outputs o[1] / o[3]), which is all this service needs.
EARLY_TRIES, EARLY_STEP_S = 10, 2   # apps9: how long the cached list waits for the driver to answer its first request at boot (20 s)
WATCH_MAX = 1024              # apps9: watched folders at most (one descriptor each); the fallback scan covers the rest
NOFILE_WANT = 4096            # apps9: the descriptor limit the service asks for (launchd's default is 256)
LOG = Path('/var/log/navi48-apps.log')
KEY_CHARS = 16                # the driver keys on the first 16 characters of the process name (MAXCOMLEN)
DEFAULT_ROOTS = ('/Applications', '/Applications/*', '/Users/*/Applications', '/Users/*/Applications/*', '/Users/*/Downloads', '/Users/*/Desktop',
                 # apps5 (15 Nov): games outside /Applications: Steam's game folders (RELEASE: no machine-specific volume names)
                 '/Users/*/Library/Application Support/Steam/steamapps/common/*',
                 # apps6: the top of every mounted volume / disk image (an application opened straight from its .dmg)
                 '/Volumes/*',
                 # apps8: App Store applications installed on another disk live in its Applications folder
                 '/Volumes/*/Applications', '/Volumes/*/Applications/*',
                 # X-Plane keeps its application inside its own folder ("X-Plane 12/X-Plane.app"), wherever the user put that folder
                 '/Users/*/X-Plane*', '/Users/*/Desktop/X-Plane*', '/Users/*/Downloads/X-Plane*', '/Volumes/*/X-Plane*')
# apps11 (23 Dec 2026): Minecraft runs in a Java that its launcher downloads into the home folder, a bare program in no application: it was
# never found, the kernel refused it, and the game was drawn by macOS's software OpenGL (26.4.1 froze on an RX 9070 XT; fluid once its Java
# was on the list). Only the launchers' own Java folders are looked at, and each Java found is pinned by its exact place, never by its
# signature's team or by the name alone: another Java on the Mac stays refused.
GAME_JAVA = tuple('/Users/*/' + p + '/jre.bundle/Contents/Home/bin/java' for p in (
    'Library/Application Support/minecraft/runtime/*/*/*',               # Mojang's launcher: <runtime>/<platform>/<runtime>
    'Library/Application Support/tlauncher/mojang_jre/*/*/*'))
HELPER_DIRS = ('Contents/Frameworks', 'Contents/Helpers', 'Contents/Library/LoginItems', 'Contents/XPCServices')
# Which nested helper bundles get an entry: only the ones that do GPU work. Chromium / Electron name that process
# "<App> Helper (GPU)" (or "... GPU)"), and some builds use the plain "<App> Helper". Updaters, installers, renderers, alert
# and indexing helpers never open a Metal device of their own and would only use up the kernel's entries.
def gpu_helper(name):
    return 'GPU' in name or name.endswith(' Helper')


# apps7 (0.1.92): priority tier (b), see effective(). Case-insensitive. A "GPU" word anywhere: Chromium / Electron GPU helpers ("Google Chrome
# Helper (GPU)", "Google Chrome Helper (Aperitif GPU)", "Discord Helper (GPU)", "Spotify Helper (GPU)"), Safari's com.apple.WebKit.GPU.
# Names starting with RDNA4 (RDNA4Control, RDNA4 Settings ...). Browsers' and video services' own executable names, exactly.
PRIORITY_RE = re.compile(r'(?i)(?:^|[^a-z])gpu(?:[^a-z]|$)|^rdna4')
PRIORITY_NAMES = frozenset(n.casefold() for n in (
    'Safari', 'Google Chrome', 'Google Chrome Canary', 'Chromium', 'Microsoft Edge', 'firefox', 'Brave Browser', 'Opera', 'Vivaldi', 'Arc',
    'Orion', 'zen', 'Thorium', 'com.apple.WebKit.GPU', 'com.apple.WebKit.WebContent', 'VTDecoderXPCService', 'VTEncoderXPCService'))


def priority(name):
    return name.casefold() in PRIORITY_NAMES or PRIORITY_RE.search(name) is not None


# apps7 (0.1.92): names the AUTOMATIC discovery never adds (case-insensitive; a name in allow.txt is always kept). Conservative: only tools
# that never draw with the GPU and only took table entries on the tester's Mac (uninstallers, licence managers / cleaners, updaters) and the
# two generic executables macOS gives script applets ("applet") and Automator applications ("Automator Application Stub"), which would key
# every such applet as one name anyway. Anything else stays discovered; exclude.txt (--deny) covers the rest.
NON_GPU = re.compile(r'(?i)uninstall|cleaner|license|licence|updater|^applet$|^automator application stub$')


def non_gpu(name):
    return NON_GPU.search(name) is not None
SCAN_PERIOD_S = 10            # apps6: fallback full scan (was 30); the folders are also watched with kqueue
BURST_S, BURST_STEP_S = 60, 1 # after a change in a watched folder: scan every second for a minute (a copy lands in pieces) ...
BURST_FAST_S, BURST_FAST_STEP_S = 3, 0.1  # ... and every 0.1 s for the first 3 s (the folder event comes before Info.plist is written)
SETTLE_S = 120                # a bundle changed less than this long ago (ctime) is re-read at every scan, not served from the cache
# apps6: bare executables inside a bundle (no Info.plist of their own). Folder, how many levels below it.
# apps6b (17 Nov 10:45): + Electron's unpacked native modules (Streamlabs' video engine obs64 sits at
# Resources/app.asar.unpacked/node_modules/obs-studio-node/bin/obs64), bounded by TOOL_LIST_BUDGET folder listings per application
TOOL_DIRS = (('Contents/MacOS', 0), ('Contents/Frameworks', 0), ('Contents/Helpers', 0), ('Contents/Resources', 1), ('Contents/Resources/app.asar.unpacked', 5))
TOOLS_PER_APP = 6
TOOL_LIST_BUDGET = 600
# a bundled UI toolkit links Metal / OpenGL only to draw windows: never followed when looking for a tool's GPU use
UI_FRAMEWORK = re.compile(r'^(Electron Framework|Chromium Embedded Framework|Qt\w*|Sparkle|Squirrel|Mantle|ReactiveObjC)$')
GPU_FRAMEWORKS = frozenset(('Metal', 'MetalKit', 'MetalPerformanceShaders', 'MetalPerformanceShadersGraph', 'MetalFX', 'VideoToolbox', 'OpenGL'))
GENERIC_TOOL = re.compile(r'(?i)updat|crash|report|install|relaunch|uninst')
SKIP_DIR_SUFFIX = ('.app', '.xpc', '.framework', '.bundle', '.plugin', '.appex', '.lproj', '.dSYM')


def require(ok, why):
    if not ok:
        raise RuntimeError(why)


def sha(raw):
    return hashlib.sha256(raw).hexdigest()


def valid_name(name):
    return isinstance(name, str) and re.fullmatch(NAME_RE, name) is not None and name == name.strip()


def key16(name):
    return name[:KEY_CHARS]


def effective(manual, found, excluded, limit=KERNEL_MAX):
    """What goes to the kernel, in priority order (apps7): (a) the hand-kept list, in its own order; (b) discovered names that do GPU work
    for others or are known GPU-heavy (priority(): GPU helpers, browsers, video services, RDNA4 apps); (c) the other discovered names.
    (b) and (c) are alphabetical (case-insensitive), minus the excluded names and the NON_GPU utilities (never a hand-kept name); one entry
    per 16-character key; at most `limit`. Returns (names, left_out). The order is also the early NVRAM list's (nb/applist.py: its head)."""
    out, seen, left = [], set(), []
    blocked = {key16(n) for n in excluded}
    auto = sorted((f for f in found if key16(f) not in blocked and not non_gpu(f)), key=lambda n: (not priority(n), n.casefold(), n))
    for n in list(manual) + auto:
        k = key16(n)
        if k in seen:
            continue
        seen.add(k)
        (out if len(out) < limit else left).append(n)
    return out, left


def descend(entry):
    """Folders worth looking into for helper bundles. Chromium keeps its helpers at
    Contents/Frameworks/<X> Framework.framework/Versions/<version>/Helpers/<X> Helper (GPU).app; resource folders are skipped."""
    return (entry.endswith('.framework') or entry in ('Versions', 'Helpers', 'Frameworks', 'XPCServices', 'Library', 'LoginItems', 'A', 'Current')
            or entry[:1].isdigit())


def helper_bundles(folder, list_dir, depth, budget):
    for entry in sorted(list_dir(folder)):
        if budget[0] <= 0:
            return
        path = folder + '/' + entry
        if entry.endswith(('.app', '.xpc')):
            yield path
        elif depth > 0 and descend(entry):
            budget[0] -= 1
            yield from helper_bundles(path, list_dir, depth - 1, budget)


def bundle_names(app, read_info, list_dir, where=None):
    """Executable names of one .app: its own, then its GPU-capable helpers (nested .app / .xpc bundles, at most 5 levels down).
    apps10: `where` (a dict) receives name -> the bundle that executable belongs to."""
    names = []
    main = read_info(app)
    if main and valid_name(main):
        names.append(main)
        if where is not None:
            where[main] = app
    budget = [200]                                         # folder listings per application: a bound, not a tuning knob
    for sub in HELPER_DIRS:
        for inner in helper_bundles(app + '/' + sub, list_dir, 5, budget):
            n = read_info(inner)
            if n and valid_name(n) and gpu_helper(n) and n not in names:
                names.append(n)
                if where is not None:
                    where[n] = inner
    return names


def macho_links(read_at):
    """Install names a Mach-O executable or library loads (LC_LOAD_DYLIB, weak, re-export, lazy, upward), from read_at(offset, n) -> bytes.
    A fat file is read through its x86_64 slice (the first slice if there is none). Returns (filetype, [names]) or None if not Mach-O."""
    h = read_at(0, 4096)
    if len(h) < 32:
        return None
    off = 0; magic = struct.unpack_from('>I', h)[0]
    if magic in (0xcafebabe, 0xcafebabf):
        n = struct.unpack_from('>I', h, 4)[0]; size = 20 if magic == 0xcafebabe else 32
        if not 0 < n <= 16 or 8 + n * size > len(h):
            return None
        slices = [struct.unpack_from('>iiI' if size == 20 else '>iiQ', h, 8 + i * size) for i in range(n)]
        off = next((s[2] for s in slices if s[0] == 0x01000007), slices[0][2])
        h = read_at(off, 32)
        if len(h) < 32:
            return None
    magic = struct.unpack_from('<I', h)[0]
    if magic not in (0xfeedfacf, 0xfeedface):
        return None
    filetype, ncmds, sizeofcmds = struct.unpack_from('<III', h, 12)
    if ncmds > 4096 or sizeofcmds > (1 << 20):
        return None
    lc = read_at(off + (32 if magic == 0xfeedfacf else 28), sizeofcmds); p = 0; out = []
    for _ in range(ncmds):
        if p + 8 > len(lc):
            break
        cmd, size = struct.unpack_from('<II', lc, p)
        if size < 8:
            break
        if cmd in (0xc, 0x80000018, 0x8000001f, 0x20, 0x80000023) and p + 12 <= len(lc):
            name_off = struct.unpack_from('<I', lc, p + 8)[0]
            out.append(lc[p + name_off:p + size].split(b'\0')[0].decode('utf-8', 'replace'))
        p += size
    return filetype, out


def frameworks(names):
    """System framework names in a list of install names ('/System/Library/Frameworks/Metal.framework/Versions/A/Metal' -> 'Metal')."""
    return {c[:-10] for n in names for c in n.split('/') if c.endswith('.framework')}


def tool_uses_gpu(path, app, links):
    """A bare executable counts if it links a GPU or video framework itself, or through the bundle's OWN libraries (@executable_path /
    @loader_path / @rpath; a .dylib or a non-UI .framework) at most two steps away: ffmpeg -> libavcodec -> VideoToolbox, obs64 -> libobs ->
    libavcodec -> VideoToolbox (apps6b). A library is looked up next to the one that loads it, next to the executable, in ../Frameworks of the
    executable and in Contents/Frameworks; at most 32 libraries per tool. links(path) -> (filetype, names) or None."""
    r = links(path)
    if not r or r[0] != 2:                                  # MH_EXECUTE only: libraries and plug-ins are not processes
        return False
    if frameworks(r[1]) & GPU_FRAMEWORKS:
        return True
    todo = [(path, 0, n) for n in r[1]]; seen = set(); checked = 0
    while todo and checked < 32:
        frm, level, n = todo.pop(0)
        if not n.startswith(('@executable_path/', '@loader_path/', '@rpath/')):
            continue
        rest = n.split('/', 1)[1]
        fw = [c[:-10] for c in rest.split('/') if c.endswith('.framework')]
        if (fw and UI_FRAMEWORK.match(fw[0])) or not (fw or rest.endswith('.dylib')):
            continue
        for d in (os.path.dirname(frm), os.path.dirname(path), os.path.dirname(path) + '/../Frameworks', app + '/Contents/Frameworks'):
            cand = os.path.normpath(d + '/' + rest)
            if cand in seen:
                break
            lib = links(cand)
            if lib:
                seen.add(cand); checked += 1
                if frameworks(lib[1]) & GPU_FRAMEWORKS:
                    return True
                if level < 1:
                    todo += [(cand, level + 1, m) for m in lib[1]]
                break
    return False


def bundle_tools(app, main, list_dir, is_file, uses_gpu, where=None):
    """apps6: names of bare executables inside one .app that use the GPU or the video engines (see tool_uses_gpu), at most TOOLS_PER_APP.
    apps10: `where` (a dict) receives name -> the tool's path."""
    out = []; budget = TOOL_LIST_BUDGET
    for sub, depth in TOOL_DIRS:
        stack = [(app + '/' + sub, depth)]
        while stack and budget > 0:
            folder, left = stack.pop(0); budget -= 1
            for entry in sorted(list_dir(folder)):
                path = folder + '/' + entry
                if entry.endswith(SKIP_DIR_SUFFIX) or entry.startswith('.'):
                    continue
                kind = is_file(path)                         # 'file' (regular, executable), 'dir', or None
                if kind == 'dir':
                    if left > 0:
                        stack.append((path, left - 1))
                    continue
                if kind != 'file' or (sub == 'Contents/MacOS' and entry == main) or not valid_name(entry) or GENERIC_TOOL.search(entry):
                    continue
                if entry not in out and entry != main and uses_gpu(path):
                    out.append(entry)
                    if where is not None:
                        where[entry] = path
                    if len(out) >= TOOLS_PER_APP:
                        return out
    return out


def discover(roots, expand, read_info, list_dir, names_of=None, tools_of=None):
    """Every application in the root folders (one level: the folder's own *.app), main executables before helpers, bare tools last (apps6).
    names_of(app) may replace bundle_names (the real Host passes a cached one); tools_of(app) gives the bare tools (none without it)."""
    apps = []
    for pattern in roots:
        for folder in sorted(expand(pattern)):
            if folder.endswith('.app'):
                continue                                   # '/Applications/*' also matches the apps themselves
            for entry in sorted(list_dir(folder)):
                if entry.endswith('.app') and folder + '/' + entry not in apps:
                    apps.append(folder + '/' + entry)
    mains, helpers, tools = [], [], []
    for app in apps:
        names = names_of(app) if names_of else bundle_names(app, read_info, list_dir)
        mains += names[:1]; helpers += names[1:]
        if tools_of and names:
            tools += tools_of(app)
    out = []
    for n in mains + helpers + tools:
        if n not in out:
            out.append(n)
    return out


def parse_names(text):
    out = []
    for line in text.splitlines():
        line = line.strip()
        if line and not line.startswith('#') and valid_name(line) and line not in out:
            out.append(line)
    return out


# ---------------------------------------------------------------- apps10: identity pins (kernel 0.1.165, native_appident_pure.h)
IDENT_DOMAIN = b'navi48-appident-1\0'
IDENT_MASK = (1 << 60) - 1
IDENT_OP_LO, IDENT_OP_ADD, IDENT_OP_CTL = 5, 6, 7
IDENT_BEGIN, IDENT_COMMIT, IDENT_DISARM, IDENT_STAT = 1, 2, 3, 4
IDENT_ARMED, IDENT_SWITCH_ON, IDENT_CAN_PATH, IDENT_CAN_TEAM = 0x1, 0x100, 0x200, 0x400
IDENT_MODES = ('on', 'off', 'strict')
TEAM_RE = r'[A-Za-z0-9]{1,32}'
# The names the shipped allow.txt seeds the list with (a test keeps the two in step). They are macOS's own programs, which the
# kernel admits from the system volume by itself, and applications that are found where they are installed: none of them is ever
# pinned by name alone. A name that is NOT here is one the user added by hand; found nowhere, it keeps working by its name.
SEED_NAMES = frozenset(('Chess', 'Maps', 'Photo Booth', 'Preview', 'QuickTime Player', 'System Information', 'system_profiler', 'Terminal',
                        'VTDecoderXPCService', 'VTEncoderXPCService', 'Geekbench 7', 'geekbench7', 'geekbench_avx2', 'geekbench_aarch64',
                        'heaven_x64.macos', 'browser_x64.macos', 'PhoneCam', 'com.apple.WebKit.GPU', 'WallpaperAerialsExtension',
                        'WallpaperMacintoshExtension', 'Simulator', 'com.apple.CoreSimulator.CoreSimulatorService',
                        'SimMetalHost', 'SimRenderServer', 'SimStreamProcessorService',
                        'Weather', 'WeatherWidget', 'Photos'))
SYSTEM_SPOTS = ('/System/Applications/%s.app', '/System/Applications/Utilities/%s.app', '/System/Library/CoreServices/%s.app',
                '/System/Library/CoreServices/Applications/%s.app', '/usr/bin/%s', '/usr/sbin/%s', '/usr/libexec/%s', '/bin/%s', '/sbin/%s')


def ident_key(kind, text):
    """One pin: 120 bits of SHA-256 over (kind, text) as two 60-bit words (lo, hi), the kernel's key_of. kind 'T' a team identifier,
    'P' a path (an executable or a folder above it), 'N' the first 16 bytes of an executable name."""
    raw = text if isinstance(text, bytes) else os.fsencode(text)
    d = hashlib.sha256(IDENT_DOMAIN + kind.encode() + raw[:1024]).digest()
    lo = int.from_bytes(d[:8], 'little') & IDENT_MASK; hi = int.from_bytes(d[8:16], 'little') & IDENT_MASK
    return (1, 0) if not (lo or hi) else (lo, hi)


DATA_UNDER_SYSTEM = ('/usr/local/', '/usr/libexec/cups/', '/usr/share/snmp/', '/System/Library/Caches/', '/System/Library/Assets/',
                     '/System/Library/AssetsV2/', '/System/Library/PreinstalledAssets/', '/System/Library/PreinstalledAssetsV2/',
                     '/System/Library/Speech/', '/System/Library/CoreServices/CoreTypes.bundle/Contents/Library/')


def system_path(path):
    """The kernel's system_path: the sealed system volume and the system cryptexes, without the folders below /System and /usr that
    are firmlinks into the data volume. A program there needs no pin."""
    if path.startswith('/System/Volumes/'):
        return path.startswith('/System/Volumes/Preboot/Cryptexes/')
    if path.startswith(DATA_UNDER_SYSTEM):
        return False
    return path.startswith(('/System/', '/usr/', '/bin/', '/sbin/'))


def pin_path(path):
    """A path as the kernel pins it: the data volume's long form (/System/Volumes/Data/...) is the short one, no trailing slash."""
    pre = '/System/Volumes/Data'
    if path.startswith(pre + '/'):
        path = path[len(pre):]
    return path.rstrip('/') or '/'


def macho_team(read_at):
    """The team identifier an executable's code signature NAMES (LC_CODE_SIGNATURE -> CodeDirectory teamOffset), or None: unsigned, ad-hoc
    signed, not Mach-O. Nothing is verified here and nothing needs to be: the kernel admits by team only a process whose signature it
    holds valid itself, so a file that merely claims a team gets nothing from the pin. Fat files: the x86_64 slice, else the first."""
    h = read_at(0, 4096)
    if len(h) < 32:
        return None
    off = 0; magic = struct.unpack_from('>I', h)[0]
    if magic in (0xcafebabe, 0xcafebabf):
        n = struct.unpack_from('>I', h, 4)[0]; size = 20 if magic == 0xcafebabe else 32
        if not 0 < n <= 16 or 8 + n * size > len(h):
            return None
        slices = [struct.unpack_from('>iiI' if size == 20 else '>iiQ', h, 8 + i * size) for i in range(n)]
        off = next((x[2] for x in slices if x[0] == 0x01000007), slices[0][2])
        h = read_at(off, 32)
        if len(h) < 32:
            return None
    if struct.unpack_from('<I', h)[0] != 0xfeedfacf:
        return None
    ncmds, sizeofcmds = struct.unpack_from('<II', h, 16)
    if ncmds > 4096 or sizeofcmds > (1 << 20):
        return None
    lc = read_at(off + 32, sizeofcmds); p = 0; sig = None
    for _ in range(ncmds):
        if p + 16 > len(lc):
            break
        cmd, size = struct.unpack_from('<II', lc, p)
        if size < 8:
            break
        if cmd == 0x1d:                                       # LC_CODE_SIGNATURE: dataoff, datasize
            sig = struct.unpack_from('<II', lc, p + 8)
        p += size
    if not sig or not 0 < sig[1] <= (256 << 20):
        return None
    blob = read_at(off + sig[0], min(sig[1], 1 << 16))        # the index and the head of the CodeDirectory (its strings come before its hashes)
    if len(blob) < 12:
        return None
    m, _, count = struct.unpack_from('>III', blob)
    if m != 0xfade0cc0 or count > 64 or 12 + 8 * count > len(blob):
        return None
    for i in range(count):
        typ, o = struct.unpack_from('>II', blob, 12 + 8 * i)
        if typ != 0:                                          # slot 0: the CodeDirectory
            continue
        if o + 52 > len(blob):
            return None
        m, _, version = struct.unpack_from('>III', blob, o)
        if m != 0xfade0c02 or version < 0x20200:
            return None
        team_off = struct.unpack_from('>I', blob, o + 48)[0]
        if not team_off or o + team_off >= len(blob):
            return None
        end = blob.find(b'\0', o + team_off, o + team_off + 64)
        team = blob[o + team_off:end].decode('ascii', 'replace') if end > 0 else ''
        return team if re.fullmatch(TEAM_RE, team) else None
    return None


def parse_paths(text):
    """allow.txt lines that are absolute paths (apps10): places pinned by hand. Names and comments are parse_names' business."""
    out = []
    for line in text.splitlines():
        line = line.strip()
        if line.startswith('/') and len(line) > 1 and not re.search(r'[\x00-\x1f\x7f]', line) and line not in out:
            out.append(line)
    return out


def pins_for(apps, manual, paths, system_has, mode='on', can_team=True, seed=SEED_NAMES, covered=()):
    """The identity pins for the kernel, and a report of what they rest on. Pure.
    apps: one (path, names, team, extra) per discovered bundle - its folder as the kernel reports it, its discovered executable names,
    the team its main executable's signature names (None: ad-hoc signed or unsigned) and [(path, team)] of its discovered helpers / tools.
    manual: the hand-kept names; paths: the hand-kept path lines; system_has(name): a program of that name is on the system volume.
      - a bundle with a team: the TEAM is pinned (a copy with another signature, or none, is not that team; the bundle's place is NOT
        pinned, so changed code in it is refused as well). A discovered helper / tool inside it that names another team, or none: that
        team, or that helper's own place.
      - a bundle without a team: its folder is pinned (the old identity for everything inside it). `strict`: not pinned at all.
      - a path line: pinned, in every mode.
      - a hand-kept name outside the seed that no bundle has, the system volume has not and no path line holds (`covered`: the
        names found at the path lines): pinned by name. `strict`: not pinned.
    Without the kernel's team function (can_team False) every bundle is pinned by its folder.
    Returns (pins, report): pins = [(kind, text)] without duplicates, teams first, then hand-kept paths, folders, names."""
    teams, folders, by_name, placed = [], [], [], set()
    report = dict(team=[], path=[], name_only=[], left_out=[])

    def add(lst, kind, text):
        if (kind, text) not in lst:
            lst.append((kind, text))
    for path, names, team, extra in apps:
        if not names:
            continue
        placed.update(key16(n) for n in names)
        if system_path(path):
            continue                                       # the kernel admits the system volume by itself
        if team and can_team:
            add(teams, 'T', team); report['team'].append(names[0])
            for xpath, xteam in extra:
                if xteam and xteam != team:
                    add(teams, 'T', xteam)
                elif not xteam and mode != 'strict' and not system_path(xpath):
                    add(folders, 'P', pin_path(xpath))
        elif mode != 'strict':
            add(folders, 'P', pin_path(path)); report['path'].append(names[0])
        else:
            report['left_out'].append(names[0])
    hand = []
    for p in paths:
        add(hand, 'P', pin_path(p))
    placed.update(key16(n) for n in covered)
    for n in manual:
        if key16(n) in placed or n in seed or system_has(n):
            continue
        if mode != 'strict':
            add(by_name, 'N', n.encode('utf-8')[:KEY_CHARS]); report['name_only'].append(n)
        else:
            report['left_out'].append(n)
    return teams + hand + folders + by_name, report


def ident_arg(op, payload):
    return (op << 60) | (payload & IDENT_MASK)


def ident_ctl(sub, value=0):
    return ident_arg(IDENT_OP_CTL, (value << 8) | sub)


def ident_keys(pins):
    """[(kind, text)] -> [(lo, hi)] in the same order, without duplicates."""
    keys = []
    for kind, text in pins:
        k = ident_key(kind, text)
        if k not in keys:
            keys.append(k)
    return keys


def ident_push(call, keys):
    """Fill the kernel's spare table with `keys` ([(lo, hi)]) and commit it: the kernel swaps the tables in one step, so an open sees the
    old pins or the new ones, and a fill that breaks off changes nothing. call(arg) -> (kr, o): one accel-104 call, kr the IOReturn and
    o the 13 result words (o[0] code, o[1] live pins, o[3] table size, o[4] flags). Returns a dict (state: 'armed', or why not)."""
    kr, o = call(ident_ctl(IDENT_STAT))
    if kr == 0xe00002c2:                                       # BadArgument: 0.1.164 and older (or the application role is off)
        return dict(state='no_identity_check_in_this_driver')
    if kr != 0:
        return dict(state='failed', step='stat', kr='%#x' % kr)
    if not o[4] & IDENT_SWITCH_ON:
        return dict(state='switched_off_by_boot_argument')
    if not o[4] & IDENT_CAN_PATH:
        return dict(state='kernel_cannot_tell_paths')
    cut = max(0, len(keys) - int(o[3]))
    if cut:
        keys = keys[:int(o[3])]                                # the order is the priority: teams and hand-kept paths first
    kr, o = call(ident_ctl(IDENT_BEGIN))
    if kr != 0:
        return dict(state='failed', step='begin', kr='%#x' % kr)
    for i, (lo, hi) in enumerate(keys):
        kr, o = call(ident_arg(IDENT_OP_LO, lo))
        if kr == 0:
            kr, o = call(ident_arg(IDENT_OP_ADD, hi))
        if kr != 0:
            return dict(state='failed', step='add', kr='%#x' % kr, sent=i)
    kr, o = call(ident_ctl(IDENT_COMMIT, len(keys)))
    if kr != 0:
        return dict(state='failed', step='commit', kr='%#x' % kr)
    return dict(state='armed', pins=len(keys), **(dict(did_not_fit=cut) if cut else {}))


def ident_sync(host, early=False):
    """Bring the kernel's identity pins in step with what is installed now. Returns a dict to log when something changed or failed, else
    None. Never raises: whatever goes wrong here, the name list works as before (an unarmed kernel decides by the name).
    early: at the start of a boot the pins of the last boot are sent along with the fresh ones (a volume that mounts late keeps its
    applications' pins until the regular pass replaces the table with exactly what is installed)."""
    try:
        mode = host.ident_mode()
        last = getattr(host, '_ident_last', None)
        opened = False
        try:
            if mode == 'off':
                if last == 'off':
                    return None
                call = host.ident_open(); opened = True
                kr, o = call(ident_ctl(IDENT_STAT))
                if kr == 0 and o[4] & IDENT_ARMED:
                    call(ident_ctl(IDENT_DISARM))
                host._ident_last = 'off'
                return dict(status='identity', state='off', note='applications are told apart by name only (apps2.py --ident on)')
            apps, manual, paths = host.ident_catalog(), host.names(), host.ident_paths()

            covered = host.ident_path_names(paths, manual) if hasattr(host, 'ident_path_names') else ()

            def build():
                want, rep = pins_for(apps, manual, paths, host.system_has, mode, getattr(host, '_ident_can_team', True), covered=covered)
                ks = ident_keys(want)
                return ks + ([k for k in host.ident_cached() if k not in ks] if early else []), rep
            keys, report = build()
            if last == (mode, frozenset(keys)):
                return None
            call = host.ident_open(); opened = True
            kr, o = call(ident_ctl(IDENT_STAT))
            if kr == 0 and bool(o[4] & IDENT_CAN_TEAM) != getattr(host, '_ident_can_team', True):
                host._ident_can_team = bool(o[4] & IDENT_CAN_TEAM)   # a kernel without the team function: every bundle by its folder
                keys, report = build()
            r = ident_push(call, keys)
            if r.get('state') == 'failed':                     # tried again at the next pass; the same failure is logged once
                if getattr(host, '_ident_error', None) == repr(r):
                    return None
                host._ident_error = repr(r)
                return dict(status='identity', mode=mode, early=early, **r)
            host._ident_last = (mode, frozenset(keys))         # also a driver without the check: asked once per change, not at every pass
            if r.get('state') == 'armed' and not early:
                host.ident_save(keys)
            host._ident_error = None
            return dict(status='identity', mode=mode, early=early, by_team=len(report['team']), by_folder=len(report['path']),
                        name_only=report['name_only'], left_out=report['left_out'], hand_paths=len(paths), **r)
        finally:
            if opened:
                host.ident_close()
    except Exception as e:
        err = repr(e)[:200]
        if getattr(host, '_ident_error', None) == err:
            return None                                        # the same failure is logged once, not at every pass
        host._ident_error = err
        return dict(status='identity', state='error', error=err)


# ---------------------------------------------------------------- config.plist on the EFI partition
def write_trial(host, plan, before, after):
    """Config -> with the arguments. Accepts a config that already has them (re-apply after a self-revert is the same call)."""
    host.identity(plan)
    ours = host.mount()
    try:
        now = host.read_config()
        previous = sha(now) in plan.get('previous_after_sha256', [])
        require(now in (before, after) or previous, 'EFI config is neither the original nor ours; not overwritten')
        if now != after:
            try:
                host.write_config(after)
                require(host.read_config() == after, 'config readback failed')
            except BaseException:
                if host.read_config() != now:
                    host.write_config(now)
                require(host.read_config() == now, 'could not put the earlier config back')
                raise
    finally:
        if ours:
            host.unmount()
    require(not ours or host.read_raw() == after, 'config is not on the device after unmount')


def restore(host, plan, before, after, reason):
    """Original config back if (and only if) ours is there."""
    host.identity(plan)
    ours = host.mount()
    try:
        now = host.read_config()
        if now == after or sha(now) in plan.get('previous_after_sha256', []):
            host.write_config(before)
            require(host.read_config() == before, 'original config readback failed')
            found = 'ours'
        else:
            found = 'original' if now == before else 'other'      # 'other' is not ours: left alone
    finally:
        if ours:
            host.unmount()
    require(found == 'other' or not ours or host.read_raw() == before, 'original config is not on the device after unmount')
    return dict(reason=reason, found=found, restored=found == 'ours', boot_id=host.boot(), time=host.time())


# ---------------------------------------------------------------- commands
def apply(host, plan, before, after):
    armed = host.trial_armed()
    require(not armed, 'a one-boot trial guard is still armed (restart once or roll it back first): ' + ', '.join(armed))
    host.install_files(plan, before, after)        # service first: a config with the arguments never exists without its safety net
    host.reset_state()
    try:
        write_trial(host, plan, before, after)
    except BaseException:
        host.clear_state()                         # service stays installed but idle (not_installed)
        raise
    return dict(status='installed', boot_args_added=plan['boot_args_added'], boot_args_also=plan.get('boot_args_also'), effective='from the next boot',
                allow_list=host.names(), restart_requested=False, gpu_commands=False)


def rollback(host, plan, before, after):
    r = restore(host, plan, before, after, 'rollback')
    host.remove_files()
    host.clear_state()
    return dict(r, status='rolled_back', service_removed=True, note='the arguments of the running boot stay until the next restart')


def edit_path(host, path, add):
    """apps10: --allow / --deny with an absolute path: a place pinned by hand (an .app, a folder, one executable). The kernel still asks
    for the executable's name to be on the list; --allow NAME adds that."""
    require(not re.search(r'[\x00-\x1f\x7f]', path) and len(path) > 1 and path == path.strip(), 'not a usable path')
    have = parse_paths(host.allow_file.read_text()) if os.path.lexists(host.allow_file) else []
    want = ([path] + have if path not in have else have) if add else [p for p in have if p != path]
    require(not add or os.path.lexists(path), 'nothing is there: ' + path)
    if want != have:
        host.save_names(host.names(), want)
    return dict(status='path pinned' if add else 'path no longer pinned', path=path, paths=want, list_changed=want != have,
                note='applied by the running service at its next pass (about 10 seconds), or at the next boot')


def edit(host, plan, name, add):
    if name.startswith('/'):
        return edit_path(host, name, add)
    require(valid_name(name), 'not a usable application name')
    names = host.names()
    changed = (name not in names) if add else (name in names)
    if changed:                                           # apps7: a name the user adds goes FIRST (the list is the kernel's priority order)
        host.save_names([name] + names if add else [n for n in names if n != name])
    excluded = host.excluded()                            # a denied name must not come back through the discovery
    if add and name in excluded:
        host.save_excluded([n for n in excluded if n != name])
    if not add and name not in excluded:
        host.save_excluded(excluded + [name])
    live = None
    if host.arguments_active(plan):
        live = host.kernel_list('add' if add else 'remove', name)
    refused = live is not None and live.get('rc') != 0
    return dict(status=('allowed' if add else 'denied') + ('_in_file_only' if refused else ''), name=name, list_changed=changed,
                allow_list=host.names(), applied_now=live,
                note='the kernel refused the request now; the file is updated and it is applied at the next boot' if refused else
                     None if live is not None else 'the arguments are not active on this boot: effective after a restart')


def last_logged(lines):
    """apps9: the names of the service's last list in the log (an "allow_list_applied" or "allow_list_FAILED" line) plus the names it added
    later; [] without one. The same reading as nb/applist.py logged() (the early NVRAM list is built from it too)."""
    names = None
    for line in lines:
        i = line.find('{')
        if i < 0 or '"status"' not in line:
            continue
        try:
            r = json.loads(line[i:])
        except ValueError:
            continue
        if not isinstance(r, dict):
            continue
        st = r.get('status'); ns = r.get('names')
        if st in ('allow_list_applied', 'allow_list_FAILED') and isinstance(ns, (list, dict)):
            names = list(ns)
        elif st == 'added_later' and names is not None and isinstance(ns, list):
            names += ns
    return [n for n in (names or []) if isinstance(n, str) and valid_name(n)]


def early_apply(host):
    """apps9 (10 Dec 2026, a 0.1.3 report: Logic Pro started 84 s after the boot was declined, the list arrived at 2 min 37 s; the wait is
    the desktop confirmation plus CONFIRM_S, not the scan): the list the service applied on an EARLIER boot goes to the kernel as soon as
    the service starts, before the desktop is confirmed. Until now only the early NVRAM list did that, and it holds 128 keys: a Mac with
    more applications had the others without the GPU for the first minutes. The names: allow.txt, then the last logged list (not when the
    discovery is off), minus exclude.txt, in the usual order and size. The full scan follows as before and adds what is new.
    Returns the names that are on the kernel's list now."""
    cached = host.cached_names() if host.auto() else []
    manual, excluded = host.names(), host.excluded()
    first, _ = effective(manual, cached, excluded, 1)
    if not first:
        return []
    r = host.kernel_list('add', first[0])
    for _ in range(EARLY_TRIES):                             # this early the driver may not answer yet: the first name waits for it
        if listed(r) or host.term:
            break
        host.pause(EARLY_STEP_S); r = host.kernel_list('add', first[0])
    if not listed(r):
        return []                                            # the driver does not take requests now: the usual path applies the list later
    names, _ = effective(manual, cached, excluded, host.kernel_max())   # asked only now: the size the driver reports
    return first + [n for n in names[1:] if listed(host.kernel_list('add', n))]


def run(host, plan, before, after):
    """The boot service."""
    if not host.installed():
        return dict(status='not_installed')
    release = bool(plan.get('release')); notes = []
    def out(**kw):                                 # apps8: what the safety net noted this boot goes into the logged line
        return dict(kw, notes=notes) if notes else dict(kw)
    if host.disabled():
        if not release:
            return dict(status='disabled')
        host.enable()                              # apps8: a release has nothing to revert; an old "disabled" is lifted
        notes.append('re-enabled: the automatic switch-off of an earlier boot was lifted')
    bad = host.unhealthy_boots()
    if bad:
        reason = 'boot(s) %s went down before the desktop was confirmed' % ', '.join(bad)
        if not release:
            return revert(host, plan, before, after, reason, bad)
        host.close_boots(bad)                      # apps8: noted once, the list is applied as usual
        host.record(dict(status='noted', reason=reason, config='not touched (the installer owns config.plist)'))
        notes.append(reason)
    if not host.arguments_active(plan):
        return out(status='arguments_not_active')
    # apps9: a release applies its last list at once (early_apply). Not after a boot that went down before its desktop was confirmed, and
    # not on the boot after WindowServer changed under an early list (early_hold): those boots wait for the confirmation as before.
    early = []
    if release and not bad and hasattr(host, 'cached_names') and not host.early_hold():
        t0 = host.time()
        early = early_apply(host)
        host.note(dict(status='cached_list_applied', count=len(early), seconds=round(host.time() - t0, 1)))
        if early and hasattr(host, 'ident_open'):  # apps10: the identity pins follow at once (the driver answers: the names just went in)
            note = ident_sync(host, early=True)
            if note:
                host.note(note)
    host.begin()
    health = host.wait_health()                    # 'ok' | 'none' (no Metal desktop this boot, or a clean shutdown) | 'bad'
    if health == 'bad':
        reason = 'WindowServer changed right after the desktop was confirmed'
        if not release:
            return revert(host, plan, before, after, reason, [host.boot()])
        host.close_boots([host.boot()])            # apps8: this boot's list is not applied; the next boot starts clean
        removed = [n for n in early if host.kernel_list('remove', n).get('rc') == 0]   # apps9: nor does the early one stay
        if early:
            host.set_early_hold(True)
        host.record(dict(status='noted', reason=reason))
        return out(status='windowserver_changed', allow_list_applied=False, reason=reason, **(dict(early_removed=len(removed)) if early else {}))
    host.mark(health)
    if health == 'ok' and hasattr(host, 'set_early_hold'):
        host.set_early_hold(False)
    if health != 'ok':
        return out(status='no_metal_desktop', allow_list_applied=False)
    # apps5 (15 Nov): the list goes to the kernel as soon as the desktop is confirmed (no longer after the 165 / 160 Hz boot steps, ~2.5 min):
    # since 0.0.803 `appallow` passes the writer gate while the desktop is live at 160 Hz, and the early NVRAM list already admits its apps
    # from the start of the boot. Programs started in the first minutes after login now get the GPU too.
    # A request the kernel did not accept is a FAILURE and is reported as one (2026-11-10: with kext 0.0.802 every add was
    # kIOReturnBusy while the desktop was live at 160 Hz, and this line still said "applied"). Three tries, 20 s apart.
    results = {}
    names, left = wanted(host)
    for attempt in range(3):
        results = {n: host.kernel_list('add', n) for n in names}
        if all(listed(r) for r in results.values()):
            ident = ident_sync(host) if hasattr(host, 'ident_open') else None   # apps10: exactly what is installed now (replaces the early table)
            return out(status='allow_list_applied', count=len(names), names=list(names), left_out=left, attempts=attempt + 1,
                        kernel_max=host.kernel_max() if hasattr(host, 'kernel_max') else KERNEL_MAX, **(dict(identity=ident) if ident else {}))
        host.pause(20)
    # apps7: the names stay in priority order (a dict keeps it; nb/applist.py takes the early list from this line too, so a failed boot
    # no longer leaves the early list of an older one in place for good)
    return out(status='allow_list_FAILED', names=results, left_out=left, attempts=3,
                kernel_max=host.kernel_max() if hasattr(host, 'kernel_max') else KERNEL_MAX)


def wanted(host):
    """(names for the kernel, names that did not fit). apps5: the limit is the size the driver reports (32 before 0.0.921, 128 after,
    1024 from 0.1.92)."""
    found = host.discover() if host.auto() else []
    limit = host.kernel_max() if hasattr(host, 'kernel_max') else KERNEL_MAX
    return effective(host.names(), found, host.excluded(), limit)


def parse_kernel_max(text):
    """The table size from `n48appallow list` ("entries on the list: N of MAX"); None when absent or implausible."""
    m = re.search(r'entries on the list: \d+ of (\d+)', text or '')
    if not m:
        return None
    v = int(m.group(1))
    return v if 1 <= v <= KERNEL_ASK_MAX else None


def watch_once(host, known):
    """One pass of the stay-running part: add what is new since `known` (a set of 16-character keys). Returns the new names."""
    names, _ = wanted(host)
    added = []
    for n in names:
        if key16(n) not in known:
            r = host.kernel_list('add', n)
            if listed(r):
                known.add(key16(n)); added.append(n)
    return added


def listed(r):
    """The name is on the kernel's list: rc 0 with code 0 (added) or 4 (already there)."""
    return r.get('rc') == 0 and r.get('code') in (0, 4)


def revert(host, plan, before, after, reason, boots):
    # RELEASE: nothing on the EFI is touched; the service only stops giving applications the GPU until the next install.
    r = dict(reason=reason, config='not touched (the installer owns config.plist)') if plan.get('release') else restore(host, plan, before, after, reason)
    host.close_boots(boots)
    host.disable(reason)
    host.record(r)
    return dict(r, status='reverted_and_disabled')


# ---------------------------------------------------------------- the real machine
class Host:
    state = SUPPORT / 'apps-state'
    allow_file = BASE / 'allow.txt'
    exclude_file = BASE / 'exclude.txt'
    roots_file = BASE / 'roots.txt'
    auto_off = BASE / 'auto.off'
    ident_off = BASE / 'ident.off'           # apps10: --ident off
    ident_strict = BASE / 'ident.strict'     # apps10: --ident strict

    def __init__(self):
        self.term = False

    def command(self, args, ok=(0,), timeout=60):
        p = subprocess.run(args, capture_output=True, text=True, timeout=timeout, env=ENV)
        require(p.returncode in ok, repr(args) + ': ' + p.stdout[-600:] + p.stderr[-600:])
        return p.stdout

    def time(self):
        return time.time()

    def boot(self):
        return self.command(['/usr/sbin/sysctl', '-n', 'kern.bootsessionuuid']).strip().upper()

    def trial_armed(self):
        return sorted(str(q) for q in SUPPORT.glob('*-state/armed.json'))

    def arguments_active(self, plan):
        words = self.command(['/usr/sbin/sysctl', '-n', 'kern.bootargs']).split()
        if all(w in words for w in plan['boot_args_added'].split()):
            return True
        # kernel 0.0.991: a switch that is not on the boot-args line may be built into the driver; the driver publishes the value it
        # uses ("Navi48,BootSwitches"). A switch written on the line is taken from the line only.
        try:
            reg0 = subprocess.run(['/usr/sbin/ioreg', '-r', '-c', 'Navi48Bringup', '-d1', '-w0'], capture_output=True, text=True,
                                  timeout=30, env=ENV).stdout
        except (OSError, subprocess.SubprocessError):
            reg0 = ''
        m = re.search(r'"Navi48,BootSwitches" = "([^"]*)"', reg0)
        named = {w.split('=', 1)[0] for w in words if '=' in w}
        effective = words + [w for w in (m.group(1).split() if m else []) if '=' in w and w.split('=', 1)[0] not in named]
        if all(w in effective for w in plan['boot_args_added'].split()):
            return True
        # rc4k: a tester card's "Step 4: desktop" turns navi48-apps / navi48-multisession on INSIDE the driver for that one boot
        # (no boot-args); the driver says so with the property Navi48,TesterDesktop
        try:
            reg = subprocess.run(['/usr/sbin/ioreg', '-r', '-c', 'Navi48Bringup', '-d1', '-l', '-w0'], capture_output=True, text=True,
                                 timeout=30, env=ENV).stdout
        except (OSError, subprocess.SubprocessError):
            return False
        return '"Navi48,TesterDesktop" = "armed for this boot"' in reg

    # --- EFI
    def info(self):
        return plistlib.loads(subprocess.run(['/usr/sbin/diskutil', 'info', '-plist', self.volume], capture_output=True,
                                             timeout=60, env=ENV).stdout)

    def identity(self, plan):
        self.volume = plan['volume_uuid']
        d = None
        for _ in range(plan.get('disk_wait_s', 1)):
            try:
                d = self.info()
                if d.get('VolumeUUID') == self.volume:
                    break
            except Exception:
                d = None
            time.sleep(1)
        require(d is not None, 'EFI partition not found')
        for key, want in {'VolumeUUID': plan['volume_uuid'], 'DiskUUID': plan['partition_uuid'], 'Content': 'EFI',
                          'FilesystemType': 'msdos', 'VolumeName': 'EFI'}.items():
            require(d.get(key) == want, 'wrong EFI partition: ' + key)
        self.device = d['DeviceNode']

    def mount(self):
        if self.info().get('MountPoint'):
            ours = False
        else:
            self.command(['/usr/sbin/diskutil', 'mount', self.volume]); ours = True
        d = self.info()
        require(d.get('MountPoint') == str(MOUNT) and d.get('WritableVolume') is True, 'EFI partition is not mounted writable')
        require(stat.S_ISREG((MOUNT / CONFIG).lstat().st_mode), 'config is not a regular file')
        return ours

    def unmount(self):
        self.command(['/usr/sbin/diskutil', 'unmount', self.volume])
        require(not self.info().get('MountPoint'), 'EFI partition still mounted')

    def read_config(self):
        return (MOUNT / CONFIG).read_bytes()

    def write_config(self, raw):
        path = MOUNT / CONFIG
        fd, name = tempfile.mkstemp(prefix='.n48-apps2-', dir=path.parent)
        try:
            with os.fdopen(fd, 'wb') as f:
                f.write(raw); f.flush(); os.fsync(f.fileno())
            os.replace(name, path)
        finally:
            if os.path.exists(name):
                os.unlink(name)
        d = os.open(str(path.parent), os.O_RDONLY)
        try:
            os.fsync(d)
        finally:
            os.close(d)

    def read_raw(self):
        return fat32_read(self.device, CONFIG)

    # --- files
    def _put(self, raw, dst, mode):
        fd, name = tempfile.mkstemp(prefix='.n48-apps2-', dir=dst.parent)
        try:
            with os.fdopen(fd, 'wb') as f:
                os.fchown(f.fileno(), 0, 0); os.fchmod(f.fileno(), mode); f.write(raw); f.flush(); os.fsync(f.fileno())
            os.replace(name, dst)
        finally:
            if os.path.exists(name):
                os.unlink(name)

    def _root_dir(self, p, mode):
        if not os.path.lexists(p):
            os.mkdir(p, mode)
        s = os.lstat(p)
        require(stat.S_ISDIR(s.st_mode) and s.st_uid == 0 and not s.st_mode & 0o022, 'unsafe folder: ' + str(p))
        os.chown(p, 0, 0); os.chmod(p, mode)

    def install_files(self, plan, before, after):
        files = {n: (HERE / n).read_bytes() for n in ('apps2.py', 'plan.json', 'n48appallow')}
        files.update({'config.before.plist': before, 'config.after.plist': after})
        require(sha(files['n48appallow']) == plan['n48appallow_sha256'], 'allow-list tool changed')
        require(os.path.isdir('/usr/local/navi48') and os.path.isdir(SUPPORT), 'Navi48 folders missing')
        self._root_dir(BASE, 0o755)
        self._root_dir(self.state, 0o700)
        for name, mode in INSTALLED.items():
            self._put(files[name], BASE / name, mode)
        if not os.path.lexists(self.allow_file):          # an existing list is the user's: kept
            self._put((HERE / 'allow.txt').read_bytes(), self.allow_file, 0o644)
        self._put((HERE / PLIST).read_bytes(), DAEMONS / PLIST, 0o644)
        for name in INSTALLED:
            require(sha((BASE / name).read_bytes()) == sha(files[name]), 'install verify failed: ' + name)
        os.sync()

    def remove_files(self):
        subprocess.run(['/bin/launchctl', 'bootout', SERVICE], capture_output=True)       # not loaded -> ignored
        for p in [DAEMONS / PLIST, self.allow_file, self.exclude_file, self.roots_file, self.auto_off] + [BASE / n for n in INSTALLED]:
            if os.path.lexists(p):
                require(p.is_file() and not p.is_symlink(), 'not a file: ' + str(p)); os.unlink(p)
        if os.path.isdir(BASE) and not os.listdir(BASE):
            os.rmdir(BASE)
        os.sync()

    # --- state
    def _json(self, path, obj):
        if os.path.lexists(path):
            os.unlink(path)
        fd = os.open(str(path), os.O_WRONLY | os.O_CREAT | os.O_EXCL | os.O_NOFOLLOW, 0o600)
        with os.fdopen(fd, 'w') as f:
            json.dump(obj, f, indent=1); f.write('\n'); f.flush(); os.fsync(f.fileno())
        d = os.open(str(path.parent), os.O_RDONLY)
        try:
            os.fsync(d)
        finally:
            os.close(d)

    def _marks(self):
        return sorted(os.listdir(self.state)) if os.path.isdir(self.state) else []

    def reset_state(self):
        for n in self._marks():
            os.unlink(self.state / n)
        self._json(self.state / 'installed.json', dict(boot_id=self.boot(), time=self.time()))

    def clear_state(self):
        for n in self._marks():
            os.unlink(self.state / n)

    def installed(self):
        return os.path.lexists(self.state / 'installed.json')

    def disabled(self):
        return os.path.lexists(self.state / 'disabled.json')

    def disable(self, reason):
        self._json(self.state / 'disabled.json', dict(reason=reason, boot_id=self.boot(), time=self.time()))

    def enable(self):
        try:
            os.unlink(self.state / 'disabled.json')
        except OSError:
            pass

    def begin(self):
        self._json(self.state / (self.boot() + '.begin'), dict(time=self.time()))

    # --- apps9: the cached list at the start of the boot
    def cached_names(self):
        try:
            with open(LOG, errors='replace') as f:
                f.seek(0, os.SEEK_END); size = f.tell(); f.seek(max(0, size - (8 << 20)))      # the last lines are enough
                return last_logged(f.read().splitlines())
        except OSError:
            return []

    def early_hold(self):
        return os.path.lexists(self.state / 'early-hold.json')

    def set_early_hold(self, on):
        if on:
            self._json(self.state / 'early-hold.json', dict(boot_id=self.boot(), time=self.time()))
        else:
            try:
                os.unlink(self.state / 'early-hold.json')
            except OSError:
                pass

    def note(self, d):
        print(time.strftime('%Y-%m-%d %H:%M:%S ') + json.dumps(d), flush=True)

    def mark(self, health):
        self._json(self.state / (self.boot() + '.' + health), dict(time=self.time()))

    def unhealthy_boots(self):
        names = self._marks(); me = self.boot(); out = []
        for n in names:
            if n.endswith('.begin') and n[:-6] != me and not any(n[:-6] + s in names for s in ('.ok', '.none', '.closed')):
                out.append(n[:-6])
        return out

    def close_boots(self, boots):
        for b in boots:
            self._json(self.state / (b + '.closed'), dict(time=self.time(), by=self.boot()))

    def record(self, result):
        self._json(self.state / 'last-revert.json', result)

    # --- waiting (file metadata, process list and launchd state only: no GPU helper)
    def _ws_pid(self):
        p = subprocess.run(['/usr/bin/pgrep', '-x', 'WindowServer'], capture_output=True, text=True, env=ENV).stdout.split()
        return int(p[0]) if len(p) == 1 else None

    def pause(self, s):
        self._sleep(s)

    def _sleep(self, s):
        end = time.time() + s
        while time.time() < end and not self.term:
            time.sleep(min(1.0, max(0.0, end - time.time())))

    def wait_health(self):
        signal.signal(signal.SIGTERM, lambda *_: setattr(self, 'term', True))      # a clean shutdown is not a failed boot
        receipt = SUPPORT / 'desktop-startup-state/receipt.json'; me = self.boot(); end = time.time() + HEALTH_WAIT_S
        pid = None
        while time.time() < end and not self.term:
            try:
                r = json.loads(receipt.read_text())
                if r.get('boot_id') == me:
                    pid = r.get('ws_pid'); break
            except (OSError, ValueError):
                pass
            self._sleep(2)
        if pid is None:
            return 'none'
        end = time.time() + CONFIRM_S
        while time.time() < end and not self.term:
            if self._ws_pid() != pid:
                return 'bad'
            self._sleep(5)
        return 'none' if self.term else 'ok'

    def wait_quiet(self):
        """This boot's HDMI 165 result is on disk (so a user is logged in) and the three boot services have exited."""
        result = SUPPORT / 'hdmi165-state' / (self.boot() + '.result.json'); end = time.time() + QUIET_WAIT_S
        while time.time() < end and not self.term:
            if os.path.lexists(result):
                states = [subprocess.run(['/bin/launchctl', 'print', 'system/' + s], capture_output=True, text=True, env=ENV).stdout
                          for s in BOOT_SERVICES]
                if all(re.search(r'^\s*state = not running\s*$', t, re.M) for t in states):
                    self._sleep(5)
                    return not self.term
            self._sleep(5)
        return False

    # --- allow-list
    def names(self):
        return parse_names(self.allow_file.read_text()) if os.path.lexists(self.allow_file) else []

    def excluded(self):
        return parse_names(self.exclude_file.read_text()) if os.path.lexists(self.exclude_file) else []

    def save_excluded(self, names):
        text = '# apps2: names the automatic discovery must not add (written by apps2.py --deny).\n'
        self._put((text + ''.join(n + '\n' for n in names)).encode(), self.exclude_file, 0o644)

    def auto(self):
        return not os.path.lexists(self.auto_off)

    def set_auto(self, on):
        if on and os.path.lexists(self.auto_off):
            os.unlink(self.auto_off)
        if not on and not os.path.lexists(self.auto_off):
            self._put(b'automatic discovery switched off\n', self.auto_off, 0o644)

    def roots(self):
        if os.path.lexists(self.roots_file):
            return [l.strip() for l in self.roots_file.read_text().splitlines() if l.strip().startswith('/')]
        return list(DEFAULT_ROOTS)

    def discover(self):
        import glob

        def ropen(path):
            """A user's file read by this root service: opened without waiting (a FIFO planted in a bundle would otherwise stop the
            service for good) and read only when it is a regular file."""
            fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)
            try:
                if not stat.S_ISREG(os.fstat(fd).st_mode):
                    raise OSError('not a regular file')
                return os.fdopen(fd, 'rb')
            except BaseException:
                os.close(fd); raise

        def read_info(bundle):
            try:
                with ropen(bundle + '/Contents/Info.plist') as f:
                    v = plistlib.load(f).get('CFBundleExecutable')
                return v if isinstance(v, str) else None
            except Exception:
                return None                                # an unreadable or odd bundle is skipped, never an error

        def list_dir(folder):
            try:
                return os.listdir(folder)
            except OSError:
                return []
        def is_file(path):
            try:
                s = os.lstat(path)
            except OSError:
                return None
            if stat.S_ISDIR(s.st_mode):
                return 'dir'
            return 'file' if stat.S_ISREG(s.st_mode) and s.st_mode & 0o111 and s.st_size >= 4096 else None

        def links(path):
            try:
                with ropen(path) as f:
                    def read_at(off, n):
                        f.seek(off); return f.read(n)
                    return macho_links(read_at)
            except (OSError, struct.error, ValueError, OverflowError):
                return None
        def team_of(path):
            try:
                with ropen(path) as f:
                    def read_at(off, n):
                        f.seek(off); return f.read(n)
                    return macho_team(read_at)
            except (OSError, struct.error, ValueError, OverflowError):
                return None
        cache = self.__dict__.setdefault('_bundles', {})
        now = time.time()
        catalog = []

        def entry(app):
            """(names, tools) of one bundle; re-read when it changed, and at every scan while it is young (apps6: a copy lands in pieces and
            Finder keeps the source's mtimes, so the inode change times decide)."""
            try:
                a, c = os.stat(app), os.stat(app + '/Contents')
            except OSError:
                return [], []
            stamp = (a.st_mtime, c.st_mtime, a.st_ctime, c.st_ctime)
            young = now - max(a.st_ctime, c.st_ctime) < SETTLE_S
            if young or cache.get(app, (None,))[0] != stamp:
                where = {}
                names = bundle_names(app, read_info, list_dir, where)
                tools = bundle_tools(app, names[0], list_dir, is_file, lambda p: tool_uses_gpu(p, app, links), where) if names else []
                # apps10: what the identity pins need of this bundle - its folder as the kernel reports it, the team its main executable's
                # signature names, and each discovered helper / tool with its own (a helper's place is its bundle, a tool's its file).
                ident = None
                if names:
                    extra = [(self.canon(where[n]), team_of(where[n] + '/Contents/MacOS/' + n if n in names else where[n]))
                             for n in names[1:] + tools if n in where]
                    ident = (self.canon(app), names + tools, team_of(app + '/Contents/MacOS/' + names[0]), extra)
                cache[app] = (stamp, names, tools, ident)
            if cache[app][3] is not None and cache[app][3] not in catalog:
                catalog.append(cache[app][3])
            return cache[app][1], cache[app][2]
        found = discover(self.roots(), glob.glob, read_info, list_dir, lambda app: entry(app)[0], lambda app: entry(app)[1])
        for path in self.game_java(is_file):                   # apps11
            catalog.append((path, ['java'], None, []))
            if 'java' not in found:
                found.append('java')
        self._catalog, self._catalog_at = catalog, time.time()
        return found

    def game_java(self, is_file):
        """apps11: the Java programs of the Minecraft launchers, as the kernel reports their places. A link is not followed to a program of
        another name or outside the pattern's own runtime folder."""
        import glob
        out = []
        for pattern in GAME_JAVA:
            for path in sorted(glob.glob(pattern)):
                if is_file(path) != 'file':
                    continue
                real = self.canon(path)
                if pin_path(real) == path and real not in out:
                    out.append(real)
        return out

    # --- apps10: the identity pins (kernel 0.1.165)
    def canon(self, path):
        """The path the KERNEL reports for this file or folder (fcntl F_GETPATH: symbolic links resolved, the volume's own spelling), which
        is what a pin has to be made from. A path that cannot be opened stays as it is."""
        try:
            import fcntl
            fd = os.open(path, os.O_RDONLY | os.O_NONBLOCK)   # never waits (a FIFO); nothing is read from it
            try:
                return os.fsdecode(fcntl.fcntl(fd, 50, bytes(1024)).split(b'\0')[0]) or path   # F_GETPATH
            finally:
                os.close(fd)
        except OSError:
            return path

    def ident_catalog(self):
        """One (path, names, team, extra) per discovered bundle (pins_for). The scan of the pass that just ran is used; none when the
        automatic discovery is off (then only path lines and hand-kept names are pinned, and the system volume needs none)."""
        if not self.auto():
            return []
        if time.time() - getattr(self, '_catalog_at', 0) > 5:
            self.discover()
        return list(self._catalog)

    def ident_mode(self):
        return 'off' if os.path.lexists(self.ident_off) else 'strict' if os.path.lexists(self.ident_strict) else 'on'

    def set_ident(self, mode):
        for f, m in ((self.ident_off, 'off'), (self.ident_strict, 'strict')):
            if mode == m and not os.path.lexists(f):
                self._put(('identity check: %s\n' % m).encode(), f, 0o644)
            if mode != m and os.path.lexists(f):
                os.unlink(f)

    def ident_paths(self):
        if not os.path.lexists(self.allow_file):
            return []
        return [self.canon(p) for p in parse_paths(self.allow_file.read_text())]

    def ident_path_names(self, paths, manual):
        """The hand-kept names that the path lines hold: such a name is admitted from its place, not by its name alone. A path to an
        .app: its executable (Info.plist); to a file: that file's name; to a folder: a name found as a file in it or in its bin folder."""
        out = set()
        for p in paths:
            try:
                if p.endswith('.app') and os.path.isdir(p):
                    with open(p + '/Contents/Info.plist', 'rb') as f:
                        n = plistlib.load(f).get('CFBundleExecutable')
                    if isinstance(n, str):
                        out.add(n)
                elif os.path.isdir(p):
                    out.update(n for n in manual if os.path.isfile(p + '/' + n) or os.path.isfile(p + '/bin/' + n))
                elif os.path.isfile(p):
                    out.add(os.path.basename(p))
            except (OSError, ValueError, plistlib.InvalidFileException):
                pass
        return out

    def system_has(self, name):
        return valid_name(name) and any(os.path.lexists(spot % name) for spot in SYSTEM_SPOTS)

    def ident_cached(self):
        """The pins of the last regular pass (root-only state folder), for the early arming of the next boot. [] when unreadable."""
        try:
            f = self.state / 'ident-pins.json'
            s_ = os.lstat(f)
            if not stat.S_ISREG(s_.st_mode) or s_.st_uid != 0 or s_.st_mode & 0o022:
                return []
            return [(int(lo), int(hi)) for lo, hi in json.loads(f.read_text())][:4096]
        except (OSError, ValueError, TypeError):
            return []

    def ident_save(self, keys):
        try:
            if os.path.isdir(self.state):
                self._put(json.dumps([list(k) for k in keys]).encode(), self.state / 'ident-pins.json', 0o600)
        except OSError:
            pass

    def ident_open(self):
        """A connection to the driver's root-only user client. Returns call(arg) -> (kr, o): accel action 104 with `arg`, o = the 13 result
        words. n48appallow knows the four name operations only, so the pins are sent from here (IOKit through ctypes, no helper binary)."""
        import ctypes
        k = ctypes.CDLL('/System/Library/Frameworks/IOKit.framework/IOKit')
        k.IOServiceMatching.restype = ctypes.c_void_p; k.IOServiceMatching.argtypes = [ctypes.c_char_p]
        k.IOServiceGetMatchingService.restype = ctypes.c_uint32; k.IOServiceGetMatchingService.argtypes = [ctypes.c_uint32, ctypes.c_void_p]
        k.IOServiceOpen.restype = ctypes.c_int32
        k.IOServiceOpen.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint32)]
        k.IOConnectCallScalarMethod.restype = ctypes.c_int32
        k.IOConnectCallScalarMethod.argtypes = [ctypes.c_uint32, ctypes.c_uint32, ctypes.POINTER(ctypes.c_uint64), ctypes.c_uint32,
                                                ctypes.POINTER(ctypes.c_uint64), ctypes.POINTER(ctypes.c_uint32)]
        k.IOObjectRelease.argtypes = [ctypes.c_uint32]; k.IOServiceClose.argtypes = [ctypes.c_uint32]
        task = ctypes.c_uint32.in_dll(ctypes.CDLL('/usr/lib/libSystem.B.dylib'), 'mach_task_self_').value
        service = k.IOServiceGetMatchingService(0, k.IOServiceMatching(b'Navi48Bringup'))   # the matching dictionary is consumed
        require(service != 0, 'the driver is not there')
        conn = ctypes.c_uint32(0)
        kr = k.IOServiceOpen(service, task, 0, ctypes.byref(conn))                          # type 0: the root-only client
        k.IOObjectRelease(service)
        require(kr == 0 and conn.value != 0, 'the driver refused the connection: %#x' % (kr & 0xffffffff))
        self._ident_conn = (k, conn.value)

        def call(arg):
            inp = (ctypes.c_uint64 * 2)(104, arg); out = (ctypes.c_uint64 * 16)(); n = ctypes.c_uint32(16)
            r = k.IOConnectCallScalarMethod(conn.value, 13, inp, 2, out, ctypes.byref(n))   # selector 13: the accel verbs; 3 + 13 words back
            return r & 0xffffffff, [int(v) for v in out[3:16]]
        return call

    def ident_close(self):
        c = self.__dict__.pop('_ident_conn', None)
        if c:
            c[0].IOServiceClose(c[1])

    def watch_folders(self):
        """apps6: folders whose entries are watched: every root folder that exists, and for a pattern ending in '/*' its parent (a new
        Steam game folder, a newly mounted volume or disk image appear there). Home folders and '/' are not watched."""
        import glob
        out = set()
        for pattern in self.roots():
            out.update(f for f in glob.glob(pattern) if not f.endswith('.app') and not os.path.islink(f))
            if pattern.endswith('/*'):
                out.update(glob.glob(pattern[:-2]))
        out.add('/Volumes')
        for pattern in GAME_JAVA:                              # apps11: a launcher that downloads another Java
            out.update(glob.glob(pattern.split('/*/*/*/jre.bundle')[0]))
        # apps9: at most WATCH_MAX folders, the shallow ones (the roots themselves) first. Every watched folder holds one descriptor; a Mac
        # with hundreds of folders in Downloads or in a Steam library used up launchd's 256 and every scan then failed ("scan_failed ...
        # OSError(24, 'Too many open files')", a 0.1.3 report of 8 Dec 2026). What is not watched is still found by the periodic scan.
        return sorted(sorted((f for f in out if os.path.isdir(f)), key=lambda f: (f.count('/'), f))[:WATCH_MAX])

    def wait_change(self, timeout):
        """apps6: True as soon as an entry is added, removed or renamed in a watched folder (kqueue, EVFILT_VNODE), False after `timeout`
        seconds. Waits in steps of at most one second so SIGTERM ends the service quickly."""
        kq = self.__dict__.get('_kq')
        if kq is None:
            kq = self._kq = select.kqueue(); self._fds = {}
        want = set(self.watch_folders())
        for path in list(self._fds):
            if path not in want:
                os.close(self._fds.pop(path))
        fflags = select.KQ_NOTE_WRITE | select.KQ_NOTE_DELETE | select.KQ_NOTE_RENAME | select.KQ_NOTE_LINK | select.KQ_NOTE_REVOKE
        for path in want - set(self._fds):
            try:
                fd = os.open(path, 0x8000)                   # O_EVTONLY: does not keep a volume from being ejected
            except OSError:
                continue
            self._fds[path] = fd
            kq.control([select.kevent(fd, select.KQ_FILTER_VNODE, select.KQ_EV_ADD | select.KQ_EV_CLEAR, fflags)], 0, 0)
        end = time.time() + timeout
        while not self.term:
            left = end - time.time()
            if left <= 0:
                return False
            if kq.control(None, 16, min(1.0, left)):
                for path, fd in list(self._fds.items()):     # a folder that went away (volume ejected) is opened again next time
                    if not os.path.isdir(path):
                        os.close(self._fds.pop(path))
                return True
        return False

    def save_names(self, names, paths=None):
        text = '# apps2: applications that may use Metal (executable name, one per line). Edit with apps2.py --allow / --deny.\n'
        if paths is None:                                  # apps10: the path lines stay (they are not names: parse_names skips them)
            paths = parse_paths(self.allow_file.read_text()) if os.path.lexists(self.allow_file) else []
        if paths:
            text += ''.join(n + '\n' for n in names) + '# places pinned by hand (apps10): an application, a folder or one executable\n'
            names = paths
        self._put((text + ''.join(n + '\n' for n in names)).encode(), self.allow_file, 0o644)

    def kernel_max(self):
        """apps5: the driver's table size, asked once per process (`n48appallow list`); KERNEL_MAX when it cannot be asked."""
        if getattr(self, '_kmax', None):
            return self._kmax
        try:
            tool = BASE / 'n48appallow'
            plan = json.loads((BASE / 'plan.json').read_text())
            s = tool.lstat()
            require(stat.S_ISREG(s.st_mode) and s.st_uid == 0 and not s.st_mode & 0o022 and
                    sha(tool.read_bytes()) == plan['n48appallow_sha256'], 'allow-list tool changed')
            p = subprocess.run([str(tool), 'list'], capture_output=True, text=True, timeout=30, env=ENV)
            v = parse_kernel_max(p.stdout)
        except Exception:
            v = None
        if v:
            self._kmax = v                                 # cached only when the driver answered
        return v or KERNEL_MAX

    def kernel_list(self, op, name):
        tool = BASE / 'n48appallow'
        plan = json.loads((BASE / 'plan.json').read_text())
        s = tool.lstat()
        require(stat.S_ISREG(s.st_mode) and s.st_uid == 0 and not s.st_mode & 0o022 and
                sha(tool.read_bytes()) == plan['n48appallow_sha256'], 'allow-list tool changed')
        p = subprocess.run([str(tool), op, name], capture_output=True, text=True, timeout=30, env=ENV)
        m = re.search(r'code (\d+) \(([^)]*)\)', p.stdout)
        return dict(rc=p.returncode, code=int(m.group(1)) if m else None, text=m.group(2) if m else (p.stdout + p.stderr)[-200:])


def fat32_read(device, path):
    fd = os.open(device, os.O_RDONLY)
    try:
        b = os.pread(fd, 512, 0)
        require(b[510:512] == b'\x55\xaa', 'no boot signature')
        bps, spc, reserved, nfats = struct.unpack_from('<HBHB', b, 11)
        fatsz, = struct.unpack_from('<I', b, 36)
        root, = struct.unpack_from('<I', b, 44)
        require(bps in (512, 1024, 2048, 4096) and spc and fatsz and struct.unpack_from('<H', b, 22)[0] == 0, 'not FAT32')
        data = reserved + nfats * fatsz

        def chain(n):
            raw = b''; limit = 1 << 16
            while 2 <= n < 0x0ffffff8 and limit:
                raw += os.pread(fd, spc * bps, (data + (n - 2) * spc) * bps)
                off = reserved * bps + n * 4; sec = off // bps * bps
                n = struct.unpack_from('<I', os.pread(fd, bps, sec), off - sec)[0] & 0x0fffffff; limit -= 1
            return raw

        def entries(cluster):
            raw = chain(cluster); out = {}; parts = {}
            for i in range(0, len(raw), 32):
                e = raw[i:i + 32]
                if e[0] == 0: break
                if e[0] == 0xe5: parts = {}; continue
                if e[11] == 0x0f: parts[e[0] & 0x1f] = e[1:11] + e[14:26] + e[28:32]; continue
                if e[11] & 0x08: parts = {}; continue
                short = e[0:8].decode('latin1').rstrip() + ('.' + e[8:11].decode('latin1').rstrip() if e[8:11].strip() else '')
                name = b''.join(parts[k] for k in sorted(parts)).decode('utf-16le').split('\x00')[0] if parts else short
                parts = {}
                out[name.lower()] = (struct.unpack_from('<H', e, 20)[0] << 16 | struct.unpack_from('<H', e, 26)[0],
                                     struct.unpack_from('<I', e, 28)[0], bool(e[11] & 0x10))
            return out
        cluster = root; names = path.lower().split('/')
        for p in names[:-1]:
            cluster, _, isdir = entries(cluster)[p]; require(isdir, 'not a folder: ' + p)
        first, size, isdir = entries(cluster)[names[-1]]; require(not isdir, 'not a file')
        return chain(first)[:size]
    finally:
        os.close(fd)


def load(root):
    raw = (root / 'plan.json').read_bytes()
    require(sha(raw) == PLAN_SHA, 'plan changed')
    plan = json.loads(raw)
    if plan.get('release'):
        return plan, None, None       # RELEASE: no config pair; OpenCore's config.plist belongs to the installer
    before = (root / 'config.before.plist').read_bytes(); after = (root / 'config.after.plist').read_bytes()
    require(sha(before) == plan['before_sha256'] and sha(after) == plan['after_sha256'], 'config payload changed')
    return plan, before, after


def ident_status(host):
    """apps10, read-only: the mode, what the pins would rest on, and what the kernel says (armed, pins, opens by verdict this boot)."""
    out = dict(mode=host.ident_mode(), hand_paths=host.ident_paths())
    try:
        _, rep = pins_for(host.ident_catalog(), host.names(), out['hand_paths'], host.system_has, out['mode'] if out['mode'] != 'off' else 'on',
                          covered=host.ident_path_names(out['hand_paths'], host.names()))
        out.update(by_team=len(rep['team']), by_folder=rep['path'], name_only=rep['name_only'], left_out=rep['left_out'])
        call = host.ident_open()
        try:
            kr, o = call(ident_ctl(IDENT_STAT))
        finally:
            host.ident_close()
        out['kernel'] = dict(kr='%#x' % kr) if kr != 0 else dict(
            armed=bool(o[4] & IDENT_ARMED), switch_on=bool(o[4] & IDENT_SWITCH_ON), can_tell_path=bool(o[4] & IDENT_CAN_PATH),
            can_tell_team=bool(o[4] & IDENT_CAN_TEAM), pins=o[1], table_size=o[3], commits=o[6],
            opens=dict(system=o[7], team=o[8], path=o[9], name_only=o[10], refused=o[11]), sessions_taken_away=o[12])
    except Exception as e:
        out['kernel'] = dict(error=repr(e)[:200])
    return out


def status(host):
    marks = host._marks()
    out = dict(service_files={n: os.path.lexists(BASE / n) for n in INSTALLED}, daemon=os.path.lexists(DAEMONS / PLIST),
               installed=host.installed(), disabled=host.disabled(), boot_id=host.boot(), allow_list=host.names(), marks=marks[-12:],
               automatic=host.auto(), roots=host.roots(), excluded=host.excluded(),
               discovered=host.discover() if host.auto() else [], goes_to_kernel=wanted(host)[0], left_out=wanted(host)[1],
               kernel_max=host.kernel_max(),
               kernel_bootargs_have_apps='navi48-apps=1' in host.command(['/usr/sbin/sysctl', '-n', 'kern.bootargs']).split(),
               kernel_bootargs_userq=[w for w in host.command(['/usr/sbin/sysctl', '-n', 'kern.bootargs']).split() if w.startswith('navi48-userq=')],
               trial_guards_armed=host.trial_armed(), identity=ident_status(host))
    for n in ('disabled.json', 'last-revert.json'):
        if n in marks:
            out[n] = json.loads((host.state / n).read_text())
    return out


def raise_nofile(want=NOFILE_WANT):
    """apps9: the service's own descriptor limit (launchd starts it with 256): the watched folders plus the scan's files and pipes must fit.
    Never lowered, never above the hard limit; a refusal changes nothing."""
    try:
        import resource
        soft, hard = resource.getrlimit(resource.RLIMIT_NOFILE)
        target = want if hard == resource.RLIM_INFINITY else min(want, hard)
        if soft == resource.RLIM_INFINITY or soft >= target:
            return soft
        resource.setrlimit(resource.RLIMIT_NOFILE, (target, hard))
        return target
    except (ImportError, OSError, ValueError):
        return None


def main():
    require(os.geteuid() == 0, 'root required')
    a = sys.argv[1:]
    require(a and a[0] in ('--apply', '--rollback', '--allow', '--deny', '--auto', '--ident', '--status', '--run') and
            len(a) == (2 if a[0] in ('--allow', '--deny', '--auto', '--ident') else 1) and (a[0] != '--auto' or a[1] in ('on', 'off')) and
            (a[0] != '--ident' or a[1] in IDENT_MODES),
            'usage: apps2.py --apply|--rollback|--allow NAME|--deny NAME|--auto on|off|--ident on|off|strict|--status|--run')
    mode = a[0]; host = Host()
    if mode == '--status':
        print(json.dumps(status(host), indent=1)); return
    if mode == '--run':
        require(HERE == BASE, 'the service runs only from its installed place')
    plan, before, after = load(HERE)
    if mode in ('--allow', '--deny'):
        require(host.installed(), 'apps2 is not installed')
        r = edit(host, plan, a[1], mode == '--allow')
    elif mode == '--auto':
        require(host.installed(), 'apps2 is not installed')
        host.set_auto(a[1] == 'on')
        r = dict(status='automatic discovery ' + a[1], goes_to_kernel=wanted(host)[0], left_out=wanted(host)[1],
                 note='effective at the next boot, or at once for new names while the service is running')
    elif mode == '--ident':
        require(host.installed(), 'apps2 is not installed')
        host.set_ident(a[1])
        r = dict(status='identity check ' + a[1], note='applied by the running service at its next pass (about 10 seconds), or at the next boot')
    elif mode == '--run':
        raise_nofile()
        plan = dict(plan, disk_wait_s=90)
        for attempt in range(4):                       # only a failed config write is retried; marks stay for the next boot
            try:
                r = run(host, plan, before, after); break
            except Exception as e:
                if attempt == 3:
                    raise
                print('service attempt %d failed: %r' % (attempt + 1, e), flush=True); time.sleep(15)
    else:
        require(not plan.get('release'), 'RELEASE: install / remove the driver with RDNA4 Install / RDNA4 Uninstall')
        require(HERE != BASE, 'run --apply / --rollback from the package')
        r = (apply if mode == '--apply' else rollback)(host, plan, before, after)
    print(time.strftime('%Y-%m-%d %H:%M:%S ') + json.dumps(r), flush=True)
    if mode == '--run' and r.get('status') in ('allow_list_applied', 'allow_list_FAILED'):
        # stay running: applications installed later are added about a second after they land (apps6: kqueue on the install folders,
        # SCAN_PERIOD_S fallback; only folder listings, Info.plist and Mach-O header reads; the kernel is asked only when a new name
        # appears). Ends at shutdown.
        known = {key16(n) for n, v in (r['names'].items() if isinstance(r['names'], dict) else ((n, None) for n in r['names']))
                 if v is None or listed(v)}
        serve(host, known, lambda d: print(time.strftime('%Y-%m-%d %H:%M:%S ') + json.dumps(d), flush=True))


def serve(host, known, emit, clock=time.time):
    """The stay-running part (apps6): wait for a folder change or the fallback period, then one watch pass; after a change, a pass every
    BURST_STEP_S for BURST_S. A failed wait (kqueue unusable) falls back to the plain period."""
    burst_end = 0.0; watching = True
    while not host.term:
        now = clock()
        step = (BURST_FAST_STEP_S if now < burst_end - BURST_S + BURST_FAST_S else BURST_STEP_S) if now < burst_end else SCAN_PERIOD_S
        if watching:
            try:
                if host.wait_change(step):
                    burst_end = clock() + BURST_S
            except Exception as e:                           # reported once; the plain period from then on
                emit(dict(status='watch_failed', error=repr(e)[:200])); watching = False; host.pause(step)
        else:
            host.pause(step)
        if host.term or host.disabled() or not host.installed():
            break
        try:
            added = watch_once(host, known)
            if added:
                emit(dict(status='added_later', names=added))
            note = ident_sync(host) if hasattr(host, 'ident_open') else None   # apps10: the pins follow what is installed (the scan above is reused)
            if note:
                emit(note)
        except Exception as e:
            emit(dict(status='scan_failed', error=repr(e)[:200]))


if __name__ == '__main__':
    try:
        main()
    except BaseException as e:
        print(time.strftime('%Y-%m-%d %H:%M:%S ') + 'STOP: ' + repr(e), flush=True)
        sys.exit(1)
