#!/system/bin/sh
# Runs after boot (Magisk late_start). Starts the two RG477V fixes and keeps them alive.
#
# Order matters: gammapad must grab the built-in joypad BEFORE the rumble bridge exists.
# gammapad then finds the bridge on its own (it polls for its FF device). Never restart
# gammapad mid-session: a restarted gammapad doesn't recapture the joypad (controls die
# until reboot).
MODDIR=${0%/*}
until [ "$(getprop sys.boot_completed)" = 1 ]; do sleep 2; done

: > /data/local/tmp/vibebridge.log
: > /data/local/tmp/chargeled.log

keep() {  # keep <logname> <command...>: restart it if it ever exits
    name=$1; shift
    ( while true; do "$@" >> "/data/local/tmp/$name.log" 2>&1; sleep 3; done ) &
}

keep chargeled /system/bin/sh "$MODDIR/chargeled.sh"

# wait (max 90 s) until gammapad holds an input event device = it has the joypad
i=0
while [ $i -lt 45 ]; do
    p=$(pidof gammapad)
    [ -n "$p" ] && ls -l /proc/$p/fd 2>/dev/null | grep -q /dev/input/event && break
    sleep 2; i=$((i + 1))
done
sleep 3
echo "gammapad ready after $((i * 2 + 3)) s" >> /data/local/tmp/vibebridge.log
keep vibebridge "$MODDIR/vibebridge"
