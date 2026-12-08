#!/bin/sh
# g2drot-test.sh [S07g2drot]: the guarded load of the G2D module under busybox, against a stand-in root (G2DROT_ROOT:
# /data, /run, /proc/mounts, /dev/kmsg, /dev/watchdog, /etc/image-id as files) and stubs: modprobe logs its call, what
# /data/g2drot.try held then and whether the watchdog was open around it, sync logs itself (the mark synced before the
# load), pidof answers for the dash from files, dmesg prints a file, sleep returns at once. Each case checks whether the module was loaded, the mark left behind and the kernel log line.
# From the repository root:
#   docker run --rm -e DEBIAN_FRONTEND=noninteractive -v "$PWD":/r:ro debian:stable sh -c \
#     'apt-get -qq update && apt-get -qq install -y busybox >/dev/null && sh /r/os-t113/board/dash/test/g2drot-test.sh'
set -u
S=${1:-$(cd "$(dirname "$0")/.." && pwd)/rootfs_overlay_r4/etc/init.d/S07g2drot}
BB=$(command -v busybox) || { echo "g2drot test: needs busybox"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p $T/bb $T/stub && $BB --install -s $T/bb
R=$T/r ID=0.4.0-20261209-120000 bad=0
ok() { echo "ok    $*"; }
no() { echo "FAIL  $*"; bad=$((bad + 1)); echo "--- calls"; cat $T/calls; echo "--- kmsg"; cat $R/dev/kmsg; echo "---"; }
cat > $T/stub/modprobe <<EOF
#!/bin/sh
echo "modprobe \$* [\$(tr '\n' ' ' 2>/dev/null < $R/data/g2drot.try)]" >> $T/calls
( : >&3 ) 2>/dev/null && echo "watchdog open" >> $T/calls
[ -e $T/modfail ] && { echo "modprobe: can't load module g2drot: No such device" >&2; exit 1; }
exit 0
EOF
cat > $T/stub/pidof <<EOF
#!/bin/sh
[ "\$1" = dash ] && [ -e $T/dash ] || exit 1
[ -e $T/restarts ] && { echo \$((\$(cat $T/restarts) + 1)) > $T/restarts; cat $T/restarts; exit 0; }   # a new pid each look
echo 4242
EOF
printf '#!/bin/sh\necho sync >> %s/calls\n' $T > $T/stub/sync
printf '#!/bin/sh\n' > $T/stub/sleep
printf '#!/bin/sh\ncat %s/dmesg 2>/dev/null\n' $T > $T/stub/dmesg
chmod 755 $T/stub/*

fresh() {   # a start on the card's /data, no mark, no dash yet
	rm -rf $R $T/modfail $T/dash $T/restarts $T/dmesg
	mkdir -p $R/data $R/run/dashdata $R/proc $R/dev $R/etc
	echo $ID > $R/etc/image-id
	echo "/dev/mmcblk0p3 /data ext4 rw,noatime 0 0" > $R/proc/mounts
	: > $R/dev/kmsg; : > $R/dev/watchdog; : > $T/calls
}
healthy() { : > $R/run/dash-shown; : > $T/dash; echo 4242 > $R/run/dash-ready; }
mark() { printf '%s\n%s\n' "$1" "$2" > $R/data/g2drot.try; }
go() {   # S07g2drot start (or $1), then until its last word (the judging runs in the background)
	PATH=$T/stub:$T/bb G2DROT_ROOT=$R $T/bb/sh "$S" ${1:-start}
	i=0; while [ $i -lt 50 ] && ! grep -qE 'kept on|left at|not loaded|not written|not tried again' $R/dev/kmsg; do $T/bb/sleep 0.1; i=$((i + 1)); done
}
loaded() { [ "$(grep -c '^modprobe g2drot ' $T/calls)" = 1 ] && grep -qx "modprobe g2drot \[$1\]" $T/calls &&
	[ "$(grep -n -m1 . $T/calls | cut -d: -f2)" = sync ]; }   # once, the mark already $1, synced first
armed() { grep -qx "watchdog open" $T/calls && [ "$(cat $R/dev/watchdog)" = V ]; }   # open around it, magic-closed
none() { ! grep -q modprobe $T/calls; }
gone() { [ ! -e $R/data/g2drot.try ] && [ ! -e $R/data/g2drot.try.new ]; }
left() { [ "$(tr '\n' ' ' 2>/dev/null < $R/data/g2drot.try)" = "$1" ]; }
said() { grep -q "^<5>g2drot: .*$1" $R/dev/kmsg && [ "$(wc -l < $R/dev/kmsg)" = "${2:-1}" ]; }

fresh; healthy; go
loaded "$ID 1 " && armed && gone && said "loaded: try 1 of 2" 2 && said "drew and ran 30 s: kept on" 2 &&
	ok "first start: the mark synced, loaded under the watchdog, the dash drew and ran: the mark gone" || no "first start"
fresh; healthy; mark $ID 1; go
loaded "$ID 2 " && gone && said "kept on" 2 && ok "one start cut short before: tried again, kept" || no "second try"
fresh; healthy; mark $ID 2; go
none && left "$ID 2 " && said "given up on this image .*at 2.*not loaded" && ok "two starts cut short: left out, the mark kept" ||
	no "given up"
fresh; healthy; mark 0.3.9-20261201-090000 2; go
loaded "$ID 1 " && gone && ok "another image's two: this image tries afresh" || no "new image"
fresh; healthy; mark $ID x; go
none && left "$ID x " && said "not loaded" && ok "this image's mark unreadable: left out" || no "unreadable mark"
fresh; : > $T/dash; go
loaded "$ID 1 " && left "$ID 1 " && said "did not draw in 5 min: .*left at 1 of 2" 2 &&
	ok "the dash never drew: the mark left at 1" || no "never drew"
fresh; healthy; echo 100 > $T/restarts; go
loaded "$ID 1 " && left "$ID 1 " && said "did not run 30 s ready: .*left at 1 of 2" 2 &&
	ok "the dash restarting: the mark left at 1" || no "restarts"
fresh; healthy; mark $ID 1; echo 100 > $T/restarts; go
loaded "$ID 2 " && left "$ID 2 " && said "left at 2 of 2" 2 && ok "cut short twice: the mark at 2 (the next start leaves it out)" ||
	no "second cut short"
fresh; healthy; : > $T/modfail; go
loaded "$ID 1 " && armed && left "$ID 2 " && $T/bb/sleep 0.3 && said "modprobe failed (modprobe: can't load module g2drot: No such device): not tried again on this image" &&
	ok "modprobe refused: said, the mark at 2 at once, not judged" || no "modprobe fails"
: > $R/dev/kmsg; : > $T/calls; rm $T/modfail; go
none && left "$ID 2 " && said "given up" && ok "after a refused modprobe: left out" || no "after modprobe fails"
fresh; healthy; rm $R/dev/watchdog; go
loaded "$ID 1 " && ! grep -q watchdog $T/calls && [ ! -e $R/dev/watchdog ] && gone && said "kept on" 2 &&
	ok "no watchdog: loaded without it (none made)" || no "no watchdog"
fresh; healthy; rm $R/run/dash-ready; go
loaded "$ID 1 " && left "$ID 1 " && said "did not run 30 s ready: .*left at 1 of 2" 2 &&
	ok "the dash drew and runs, not ready (a later dash stuck before its ready mark): the mark left at 1" || no "not ready"
fresh; healthy; echo 1234 > $R/run/dash-ready; go
loaded "$ID 1 " && left "$ID 1 " && said "left at 1 of 2" 2 && ok "the ready mark another dash's: the mark left at 1" ||
	no "another dash ready"
fresh; healthy; echo "[   42.000000] g2drot: job not done in 100 ms: rotate unit reset" > $T/dmesg; go
loaded "$ID 1 " && left "$ID 1 " && said "the unit failed (dmesg): .*left at 1 of 2" 2 &&
	ok "a job not done meanwhile: the mark left at 1" || no "job not done"
fresh; healthy; echo "[   42.000000] g2drot: area refused (1920 x 60 at 0,0, rot 270)" > $T/dmesg; go
loaded "$ID 1 " && left "$ID 1 " && said "the unit failed" 2 && ok "an area refused meanwhile: the mark left at 1" ||
	no "area refused"
fresh; healthy; echo "[   42.000000] g2drot: no 3686400 bytes of CMA" > $T/dmesg; go
loaded "$ID 1 " && gone && said "kept on" 2 && ok "a refusal the dash survives on two cores: kept" || no "harmless refusal"
fresh; healthy; : > $R/run/dashdata/g2drot.off; go
none && gone && said "g2drot.off on the card: not loaded" && ok "g2drot.off: left out" || no "g2drot.off"
fresh; healthy; : > $R/run/dashdata/dash.off; go
none && gone && said "dash.off on the card: not loaded" && ok "dash.off: left out" || no "dash.off"
fresh; healthy; echo "rootfs / rootfs rw 0 0" > $R/proc/mounts; go
none && gone && said "/data is not the card's, writable: not loaded" && ok "/data in RAM: left out" || no "/data in RAM"
fresh; healthy; echo "/dev/mmcblk0p3 /data ext4 ro,noatime 0 0" > $R/proc/mounts; go
none && gone && said "not loaded" && ok "/data read-only: left out" || no "/data read-only"
fresh; healthy; mkdir $R/data/g2drot.try.new; go
none && gone && said "/data/g2drot.try not written: not loaded" && ok "the mark not to be written: left out" || no "unwritable mark"
fresh; healthy; go stop; $T/bb/sleep 0.3
none && gone && [ ! -s $R/dev/kmsg ] && ok "stop: nothing" || no "stop"

[ $bad -eq 0 ] && echo "g2drot: ok" || { echo "g2drot: $bad failed"; exit 1; }
