# RG477V Fixes for GammaOS Next

A Magisk module that fixes two things on the **Anbernic RG477V** running **GammaOS Next**:

- **Rumble in games.** Games and emulators never rumbled.
- **Keyboard/touch vibration.** Didn't work before; works with the module installed (it uses the same rumble device).
- **Charge LED.** The LED now glows **red while charging** and turns **off when full**.

Tested on one RG477V with GammaOS Next v1.2.1 (rumble checked in Beyond Good & Evil, PS2, on ARMSX2 2.9.5 and in Argosy; keyboard vibration works). It doesn't modify GammaOS, and you can remove it any time.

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
the real motor. gammapad finds it on its own. The RG477V motor is on/off only, so very light rumble
(below about 10 % strength) is ignored, and any rumble stops after 8 seconds unless the game sends it again.

**Charge LED.** The LED is a red/green pair controlled by Anbernic's charger driver through
`/sys/devices/platform/charger/power_off_charge_lights` (`0.1` = red on, `0.0` = red off). On stock
firmware, only the powered-off charging screen uses it. This module turns red on while the battery
is charging and below 100 %. (At 100 % the charger keeps topping up and briefly reports "Charging"
again, so 100 % counts as full.)

**Why no green?** The charger driver takes control of the green LED pin at boot and never gives it
back, so it can't be switched while Android runs. Off while plugged in = full.

## Known limits

- The LED doesn't light while charging with the device **powered off** (GammaOS doesn't include
  Anbernic's off-mode charging app).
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
