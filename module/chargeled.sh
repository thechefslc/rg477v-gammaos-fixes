#!/system/bin/sh
# chargeled: charge indicator LED for the Anbernic RG477V on GammaOS Next.
#
# Anbernic's charger driver exposes power_off_charge_lights ("<led>.<on>", led 0 = red,
# 1 = green), but only their power-off charging app (kpoc_charger) ever writes it, and
# GammaOS doesn't ship that app. So: red while charging, off when full or unplugged.
# Green can't be used yet: the driver grabs the green GPIO at boot and never lets go.

LIGHTS=/sys/devices/platform/charger/power_off_charge_lights
BAT=/sys/class/power_supply/battery
last=""

set_red() {  # $1 = 1 on, 0 off
    [ "$1" = "$last" ] && return
    echo "0.$1" > "$LIGHTS" && last=$1
}

# At 100% the charger keeps topping up and status flips Full -> Charging again,
# so "Charging" at 100% counts as full (light off), or red would come back on forever.
while true; do
    st=$(cat $BAT/status 2>/dev/null)
    cap=$(cat $BAT/capacity 2>/dev/null)
    if [ "$st" = Charging ] && [ "${cap:-0}" -lt 100 ]; then
        set_red 1
    else
        set_red 0   # full (or topping up at 100%), Discharging, Not charging, Unknown
    fi
    sleep 5
done
