#!/bin/sh
# S3 step 1: read what the witness left in NVRAM (navi48-s3log), e.g. in the boot AFTER a wake that ended in a reset. No root,
# changes nothing. Saves a copy under wrongstack/sleep/s3/step1/runs/nvram-<time>.txt and explains the compact codes.
S=$HOME/rdna4-build/navi44/stage114
v=$(/usr/sbin/nvram navi48-s3log 2>/dev/null | /usr/bin/sed 's/^navi48-s3log[[:space:]]*//')
[ -n "$v" ] || { echo "NVRAM navi48-s3log yok: kaydedici hic yazmadi (ya da hic calismadi)"; exit 1; }
/bin/mkdir -p "$S/runs"; f="$S/runs/nvram-$(/bin/date +%Y%m%d-%H%M%S).txt"; echo "$v" > "$f"
b=$(echo "$v" | /usr/bin/sed -n 's/.* b=\([0-9]*\).*/\1/p')
echo "kayit: $f"
[ -n "$b" ] && echo "kaydin acilisi: $(/bin/date -r "$b" '+%Y-%m-%d %H:%M:%S') (bu acilis: $(/usr/sbin/sysctl -n kern.boottime | /usr/bin/sed -E 's/.*} //'))"
echo "$v" | /usr/bin/tr ' ' '\n'
cat <<'EOF'
--
sira:OLAY@acilistan beri ms[/PMCSR]   (ms uykuda ilerlemez; PMCSR = kartin PCI guc yazmaci, son iki bit 0 = D0, 3 = D3)
A armed | CS CanSystemSleep | WS SystemWillSleep | WN SystemWillNotSleep | WO SystemWillPowerOn | HP SystemHasPoweredOn
PG PagingOff | OF WillPowerOff | RS WillRestart | Cw/Cd/Cs capability will/did/snapshot from>to (hex; 1 CPU, 2 grafik, 4 ses, 8 ag)
P0 / P1 setPowerState(0 = kapali, 1 = acik)
Son satir = diske/NVRAM'e ulasan son olay. WS ya da P0 ile bitiyorsa: uyudu, uyanis mesaji gelmeden reset.
EOF
