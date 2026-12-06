#!/bin/sh
# rc6y: the RDNA4 Settings choices survive RDNA4 Uninstall -> Install (n48-install-root.sh settings_save / settings_restore).
set -eu
ROOT=$(cd "$(dirname "$0")/../.." && pwd)
SCRIPT="$ROOT/installer/n48-install-root.sh"
A=$(mktemp -d /tmp/n48-settings-test.XXXXXX)
trap 'st=$?; [ "$st" -eq 0 ] && rm -rf "$A" || echo "settings test artifacts: $A" >&2; exit "$st"' EXIT
T=0
fail() { echo "FAIL: $*" >&2; exit 1; }
eq() { [ "$1" = "$2" ] || fail "expected '$2', got '$1': $3"; T=$((T + 1)); }
has() { grep -q -- "$2" "$1" || fail "missing '$2' in $1: $3"; T=$((T + 1)); }
hasnt() { if grep -q -- "$2" "$1"; then fail "unexpected '$2' in $1: $3"; fi; T=$((T + 1)); }
run() { card=$1; shift; N48_ROOT="$root" N48_FAKE=1 N48_CARD="$card" N48_NVRAM_DIR="$nv" /bin/sh "$SCRIPT" "$@" > "$out" 2>&1; }
fresh() { root="$A/$1/root"; nv="$A/$1/nvram"; out="$A/$1/out.txt"; NB="$root/usr/local/navi48/nb"; ST="$root/Library/Application Support/RDNA4"; SET="$ST/user-settings/settings.txt"
          mkdir -p "$NB" "$nv" "$ST"; }
wipe() { rm -rf "$root/usr/local/navi48"; rm -f "$nv"/*; }      # what an uninstall leaves: no flags, no switches

# 1. an RX 9060 XT at step 7 (the tester's state on 3 Dec): everything comes back
fresh step7
: > "$NB/always-gfxmax"; : > "$NB/always-gfxcg"; echo 680 > "$NB/always-idlex"; echo 2 > "$NB/idlex-strikes"; : > "$NB/always"; : > "$NB/always-applist"
: > "$NB/no-safari-gpu"   # rc7l: Safari's GPU path switched off
printf 1 > "$nv/navi48-gva"; printf 2 > "$nv/navi48-vcnrt"; printf 1 > "$nv/navi48-gfxmax"; printf 0 > "$nv/navi48-fan-zero"
run navi44 settings-save || fail "save refused: $(cat "$out")"
has "$SET" "^card	navi44$" "card line"; has "$SET" "^nvram	navi48-gva	1$" "gva"; has "$SET" "^nvram	navi48-vcnrt	2$" "vcnrt"; has "$SET" "^nvram	navi48-fan-zero	0$" "fan-zero"
has "$SET" "^flag	always-gfxmax	$" "gfxmax flag"; has "$SET" "^flag	always-idlex	680$" "idlex flag"; has "$SET" "^flag	no-safari-gpu	$" "Safari switch"
hasnt "$SET" "idlex-strikes" "the guard's strike count is not a choice"; hasnt "$SET" "always-applist" "a default flag is not a choice"; hasnt "$SET" "navi48-gfxmax" "a one-boot switch is not saved"
wipe
run navi44 settings-restore navi44 || fail "restore refused: $(cat "$out")"
[ -f "$NB/always-gfxmax" ] && [ -f "$NB/always-gfxcg" ] || fail "clock flags not back"; T=$((T + 1))
[ -f "$NB/no-safari-gpu" ] || fail "Safari switch not back"; T=$((T + 1))
eq "$(cat "$NB/always-idlex")" 680 "idle-fix flag value"; eq "$(wc -c < "$NB/always-gfxmax" | tr -d ' ')" 0 "an empty flag stays empty"
for kv in navi48-gva=1 navi48-vcnrt=2 navi48-fan-zero=0 navi48-gfxmax=1 navi48-gfxcg=1 navi48-idlex=680; do has "$out" "(fake) nvram $kv$" "armed $kv"; done
has "$ST/receipt.txt" "^nvram	navi48-gva$" "receipt knows the switch"; has "$out" "put back from the previous install" "log line"
[ ! -e "$NB/idlex-strikes" ] || fail "strike count came back"; T=$((T + 1))

# 2. the same file on another kind of card: nothing
wipe; rm -f "$ST/receipt.txt"
run navi48 settings-restore navi48 || fail "restore refused: $(cat "$out")"
hasnt "$out" "(fake) nvram" "no switch for another card"; [ ! -e "$NB/always-gfxmax" ] || fail "flag written for another card"; T=$((T + 1)); has "$out" "another kind of card" "said why"

# 3. step 4 at the uninstall: the file mirrors it, the earlier step 7 does not come back
fresh step4; : > "$NB/always"; printf 0 > "$nv/navi48-gva"; printf 0 > "$nv/navi48-vcnrt"
mkdir -p "$(dirname "$SET")"; printf 'card\tnavi44\nflag\talways-gfxmax\t\nnvram\tnavi48-gva\t1\n' > "$SET"      # an older, higher choice
run navi44 settings-save || fail "save refused"
hasnt "$SET" "always-gfxmax" "old flag replaced"; has "$SET" "^nvram	navi48-gva	0$" "video off is kept as off"
wipe; run navi44 settings-restore navi44 || fail "restore refused"
[ ! -e "$NB/always-gfxmax" ] || fail "a flag out of nowhere"; T=$((T + 1)); hasnt "$out" "navi48-gfxmax=1" "no clock switch armed"; has "$out" "(fake) nvram navi48-gva=0$" "video stays off"

# 4. the idle fix the guard had set aside stays set aside
fresh idleoff; : > "$NB/always-gfxmax"; : > "$NB/always-gfxcg"; echo 680 > "$NB/always-idlex.off"
run navi44 settings-save || fail "save refused"; wipe; run navi44 settings-restore navi44 || fail "restore refused"
eq "$(cat "$NB/always-idlex.off")" 680 "set-aside flag"; [ ! -e "$NB/always-idlex" ] || fail "idle fix armed again"; T=$((T + 1)); hasnt "$out" "navi48-idlex=" "idle switch not armed"

# 5. an RX 9070 XT: only the fan choice
fresh fans; printf '45:30,60:35,70:45,80:60,90:80' > "$nv/navi48-fan-curve"; printf 0 > "$nv/navi48-fan-zero"; printf 1 > "$nv/navi48-gva"; echo 680 > "$NB/always-idlex"
run navi48 settings-save || fail "save refused"
has "$SET" "^nvram	navi48-fan-curve	45:30,60:35,70:45,80:60,90:80$" "curve"; hasnt "$SET" "navi48-gva" "video switch is the card's default there"; hasnt "$SET" "always-idlex" "no step on this card"
wipe; run navi48 settings-restore navi48 || fail "restore refused"
has "$out" "(fake) nvram navi48-fan-curve=45:30,60:35,70:45,80:60,90:80$" "curve back"; has "$out" "(fake) nvram navi48-fan-zero=0$" "fans always on back"; hasnt "$out" "navi48-gfxmax" "no step switch"

# 6. a file that was tampered with: every line is judged again, nothing else is written
fresh tamper; mkdir -p "$(dirname "$SET")"
printf 'card\tnavi44\nnvram\tboot-args\t-v\nnvram\tnavi48-fan-curve\t1;rm -rf /\nnvram\tnavi48-vcnrt\t9\nnvram\tcsr-active-config\t0\nflag\t../../evil\t1\nflag\talways-idlex\t4096\nflag\talways-gfxmax\tx\nnvram\tnavi48-gva\t1\n' > "$SET"
run navi44 settings-restore navi44 || fail "restore refused"
eq "$(grep -c '(fake) nvram' "$out" | tr -d ' ')" 1 "only the one valid line is written"; has "$out" "(fake) nvram navi48-gva=1$" "the valid line"
[ -z "$(ls "$NB" 2>/dev/null)" ] || fail "a flag from a bad line: $(ls "$NB")"; T=$((T + 1)); [ ! -e "$root/usr/local/evil" ] && [ ! -e "$root/usr/evil" ] || fail "path escape"; T=$((T + 1))

# 7. nothing saved: nothing happens; a link in place of the file is not followed
fresh none; run navi44 settings-restore navi44 || fail "restore refused"; eq "$(wc -c < "$out" | tr -d ' ')" 0 "silent without a file"
mkdir -p "$(dirname "$SET")"; printf 'card\tnavi44\nnvram\tnavi48-gva\t1\n' > "$A/none/elsewhere"; ln -s "$A/none/elsewhere" "$SET"
run navi44 settings-restore navi44 || fail "restore refused"; hasnt "$out" "(fake) nvram" "a link is not a settings file"

echo "settings keep test: $T checks passed"
