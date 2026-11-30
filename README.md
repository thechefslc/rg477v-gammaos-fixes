# RG477V Fixes for GammaOS Next

A Magisk module that fixes two things on the **Anbernic RG477V** running **GammaOS Next**:

- **Rumble in games.** Games and emulators never rumbled. Since v3 the strength follows the game (light hits feel light).
- **Keyboard/touch vibration.** Didn't work before; works with the module installed (it uses the same rumble device).
- **Charge LED.** **Red while charging**, **green when full** (v3), off when unplugged.

Tested on one RG477V with GammaOS Next v1.2.1 (rumble checked in Beyond Good & Evil and Shadow of the Colossus, PS2, on ARMSX2 2.9.5, in Colin McRae Rally 3 and in Argosy; keyboard vibration works). It doesn't modify GammaOS, and you can remove it any time.

## Install

1. Download `rg477v_fixes.zip` from [Releases](../../releases).
2. Open the **Magisk** app (included with GammaOS Next) → **Modules** → **Install from storage** → pick the zip.
3. Reboot.

**Remove:** Magisk → Modules → turn off or remove "RG477V Fixes" → reboot.

## What was wrong

**Rumble.** GammaOS's controller service (`gammapad`) sends game rumble to a vibrator device named
`sc27xx:vibrator`. That's the vibrator on the Unisoc-based Anbernic handhelds. The RG477V is MediaTek,
and its motor is at `/sys/class/leds/vibrator`, so game rumble went nowhere.

This module adds a small helper (`vibebridge`) that creates a rumble device with that name and drives
the real motor. gammapad finds it on its own. Very light rumble (below about 10 % strength) is ignored,
and any rumble stops after 8 seconds unless the game sends it again.

**Rumble strength (v3).** v2 said the motor was on/off only. It isn't: the motor driver lets you set its
voltage (`vib_voltage_set`), so v3 maps the game's rumble strength to 2.0 / 2.7 / 3.0 / 3.3 V, with a
short full-voltage kick first so weak rumbles still spin the motor up. You feel it in games with
variable rumble (PS1/PS2 era, e.g. Shadow of the Colossus); N64 and GameCube rumble is on/off anyway.
v3 also fixes the motor sometimes staying on after a rumble (the LED trigger's `state` was 0 after boot),
and copes with gammapad resending effects every 100 ms and running out of effect slots.

**Charge LED.** The LED is a red/green pair controlled by Anbernic's charger driver through
`/sys/devices/platform/charger/power_off_charge_lights` (`0.1` = red on, `0.0` = red off). On stock
firmware, only the powered-off charging screen uses it. This module turns red on while the battery
is charging and below 100 %, and green when it's full on the charger. Green stays on until the battery
drops below 95 %, so the charger's top-ups don't flip it back to red. Unplugged = off.

**Green (v3).** The charger driver takes the green LED pin (GPIO 118) at boot and never gives it back
(a driver bug), so the driver's own switch can't light green. The stock MediaTek debug module gives root
a raw pin control at `/proc/mtk_gpio/soc.pinctrl`, and `out 118 1` lights green. If that file is
missing, the module falls back to red only.

**LED reacts while asleep (v3).** v2 checked the battery every 5 s with a shell loop, and that timer
stops while the screen is off, so unplugging could leave red on until you woke the screen. v3's
`chargeled` waits for the kernel's charger events instead, which wake the device.

## Known limits

- The LED doesn't light while charging with the device **powered off** (GammaOS doesn't include
  Anbernic's off-mode charging app).
- The first rumble after a boot can stop a little early (gammapad sends a stop). Later ones are fine.
- Don't restart the `gammapad` service while the device is on: the built-in controls stop working
  until you reboot. (Not caused by this module; it's how gammapad behaves.)

## Build from source

Needs an arm64 cross-compiler (Debian/Ubuntu: `gcc-aarch64-linux-gnu`) and `zip`:

    ./build.sh      # -> build/rg477v_fixes.zip

`src/rumbletest.c` plays a test rumble on any input device, like a game would:

    E=$(grep -A5 'Xbox Wireless' /proc/bus/input/devices | grep -o 'event[0-9]*')
    /data/adb/modules/rg477v_fixes/rumbletest /dev/input/$E 500 65535

## Credits

Thanks to TheGammaSqueeze for GammaOS Next. This module only adds new files; it contains no code from
GammaOS or Anbernic.

## License

MIT, see [LICENSE](LICENSE).
