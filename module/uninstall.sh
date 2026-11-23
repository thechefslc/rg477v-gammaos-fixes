#!/system/bin/sh
# Turn the charge LED off when the module is removed.
echo 0.0 > /sys/devices/platform/charger/power_off_charge_lights
