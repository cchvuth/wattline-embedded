#!/bin/sh
# dash-restart (the F133's quick restart) under busybox, against stubs that log what they are asked: the order (the
# dash stopped, then Android Auto down or the station's join, then the dash started), an update, a try or an Android
# Auto start left alone (one whose lock is a dead run's, or a try already judged, not), the power cycle when no dash
# shows, none when no dash is to run, nothing it must never touch (the Wi-Fi driver, mcud, BlueZ, a reboot), and no signal
# left ignored in what it starts. It writes /run, /etc and /usr/sbin, so it runs in a throwaway container, as test_dash_aa.sh. From the root:
#   docker run --rm -e DEBIAN_FRONTEND=noninteractive -v "$PWD":/r:ro debian:stable sh -c \
#     'apt-get -qq update && apt-get -qq install -y busybox >/dev/null && sh /r/os-f133/test/test_dash_restart.sh'
set -u
X=$(cd "$(dirname "$0")/.." && pwd)/board/f133/overlay/usr/sbin/dash-restart
[ -e /.dockerenv ] || [ -e /run/.containerenv ] || { echo "dash-restart test: run it in a container (see its header)"; exit 1; }
BB=$(command -v busybox) || { echo "dash-restart test: needs busybox"; exit 1; }
T=$(mktemp -d); trap 'rm -rf "$T"' EXIT
mkdir -p /bb /stub /etc/init.d /usr/sbin /var/log/sd /run && $BB --install -s /bb
export PATH=/stub:/bb:$PATH
bad=0
ok() { echo "ok    $*"; }
no() { echo "FAIL  $*"; bad=$((bad + 1)); echo "--- calls"; cat $T/calls; echo "---"; }
stub() {   # stub PATH [BODY]: logs its name and arguments, and TERM reaching it ignored (SigIgn bit 15)
	cat > "$1" <<EOF
#!/bin/sh
ig=\$(sed -n 's/^SigIgn:[[:space:]]*//p' /proc/\$\$/status)
[ \$(( 0x\$ig & 0x4000 )) = 0 ] || echo "TERM ignored in $1" >> $T/calls
echo "\${0##*/} \$*" >> $T/calls
${2:-}
EOF
	chmod 755 "$1"
}
stub /etc/init.d/S05dash 'case $1 in stop) rm -f /run/dash-supervise.pid ;;
start) [ -e '$T'/nodash ] && exit 0; echo 1 > /run/dash-supervise.pid; [ -e '$T'/noshow ] || : > /run/dash-shown ;; esac'
stub /usr/sbin/dash-aa 'rm -f /run/dash-aa /run/dash-aa-radio'
stub /etc/init.d/S45wifi-auto; stub /etc/init.d/S03mcu
for f in /stub/modprobe /stub/rmmod /stub/insmod /stub/mcud /stub/reboot /stub/killall /etc/init.d/S46dbus-daemon /etc/init.d/S47bluetoothd; do stub $f; done
printf '#!/bin/sh\nexec /bb/sleep 0.01\n' > /stub/sleep; chmod 755 /stub/sleep   # the 90 s wait a second or so
at() { grep -nxF -- "$1" $T/calls | head -n 1 | cut -d: -f1; }
seq3() { a=$(at "$1") b=$(at "$2") c=$(at "$3"); [ -n "$a" ] && [ -n "$b" ] && [ -n "$c" ] && [ $a -lt $b ] && [ $b -lt $c ]; }
only() { [ "$(grep -v '^TERM' $T/calls | tr '\n' '|')" = "$1" ]; }
clean() { ! grep -qE '^(TERM ignored|modprobe|rmmod|insmod|mcud|reboot|killall|S46dbus|S47bluetoothd)' $T/calls; }
fresh() { rm -rf /run/dash-* /run/try-* $T/noshow $T/nodash; : > /run/dash-ready; : > /run/dash-shown; : > $T/calls; }   # (the old dash's marks)
go() { /bb/sh "$X"; }

fresh; go; seq3 'S05dash stop' 'S45wifi-auto start' 'S05dash start' && ! [ -e /run/dash-ready ] && clean &&
	! grep -q S03mcu $T/calls && grep -q 'dash-restart: back in' /var/log/sd/dash.out && ok "idle: stop, the join, start; back" || no "idle"
fresh; : > /run/dash-aa; go; seq3 'S05dash stop' 'dash-aa down' 'S05dash start' && ! grep -q S45wifi $T/calls && ! grep -q S03mcu $T/calls && clean &&
	ok "Android Auto up: down between the stop and the start" || no "AA"
fresh; mkdir -p /run/dash-update.lock; echo $$ > /run/dash-update.lock/pid; go
only 'S05dash stop|S05dash start|' && clean && ok "an update running: the dash alone" || no "update"
fresh; : > /run/try-judging; : > /run/dash-aa; go
only 'S05dash stop|S05dash start|' && clean && ok "a try being judged: the dash alone" || no "try"
fresh; mkdir -p /run/dash-update.lock; ( exit 0 ) & d=$!; wait $d; echo $d > /run/dash-update.lock/pid
: > /run/try-judging; : > /run/try-judged; go; seq3 'S05dash stop' 'S45wifi-auto start' 'S05dash start' && clean &&
	ok "a dead run's update lock, a try judged: as idle" || no "stale lock, judged try"
fresh; mkdir -p /run/dash-aa.starting; echo $$ > /run/dash-aa.starting/pid; : > /run/dash-aa-radio; go
only 'S05dash stop|S05dash start|' && clean && ok "an Android Auto start running: the dash alone" || no "AA starting"
fresh; mkdir -p /run/dash-aa.starting; ( exit 0 ) & d=$!; wait $d; echo $d > /run/dash-aa.starting/pid; : > /run/dash-aa-radio
go; seq3 'S05dash stop' 'dash-aa down' 'S05dash start' && clean && ok "a dead start's lock, the radio mark alone: down" || no "dead AA start"
fresh; : > $T/noshow; go; [ "$(tail -n 1 $T/calls)" = 'S03mcu power-cycle' ] && clean && ok "no dash on screen: the power cycle" || no "fallback"
fresh; : > $T/noshow; : > $T/nodash; go; ! grep -q S03mcu $T/calls && clean && ok "no dash to run: no power cycle" || no "dash.off"
[ $bad -eq 0 ] && echo "dash-restart: ok" || { echo "dash-restart: $bad failed"; exit 1; }
