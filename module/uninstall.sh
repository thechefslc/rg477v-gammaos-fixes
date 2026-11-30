#!/system/bin/sh
# Turn the charge LEDs (red + green) off when the module is removed.
echo 0.0 > /sys/devices/platform/charger/power_off_charge_lights
echo "out 118 0" > /proc/mtk_gpio/soc.pinctrl 2>/dev/null
# Motor back to its stock voltage.
echo 3300000 > /sys/devices/platform/soc/soc:regulator-vibrator/vib_voltage_set
