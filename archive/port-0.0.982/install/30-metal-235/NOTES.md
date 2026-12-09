# Navi48Metal 235: glass sidebars in scaled HiDPI modes

Symptom (29 Nov 2026): on the 4K monitor in a scaled HiDPI mode (3008x1692, a 6016x3384 backing), the glass sidebars of Finder and
System Settings faded, vanished or were half drawn for single frames while the mouse moved over them. 3840x2160 (1x) and the 1080p
monitor were clean; a display-mode change cured it until the next boot. Screen captures never showed it (it was in the present path).

Cause: the same id-reuse bug Metal 227 fixed for HDR. In a scaled mode CoreDisplay composites into a WORKING surface and its final
pass (GPUPass) scales it into the scanout surfaces. The driver knows surfaces by IOSurface id; a working surface had inherited the id of
a former scanout surface that the kernel's table still mapped to the pipe, so its composites (CoreDisplay, then SkyLight window by
window) were presented: unfinished frames. Command-buffer log (/private/tmp/n48m-cblog) of the broken state: composites into surface 1
presented 3146 times while the finals into 2 / 3 were mostly not; after the mode change only finals and composites into final targets.

Fix: the Metal 227 final-pass rule also in SDR on the main monitor: a composite presents only into a surface a final pass has targeted
since that id was last identified (FIFO table; an id's role is cleared when it is identified again). Live kill file (1 s):
/private/tmp/n48m-nofinalrule235. Verified by the user at 3008x1692 (Finder and System Settings).

Install (root, then restart): install-metal235.sh. Undo: rollback-metal235.sh (Metal 234 from backup/preMetal235).
