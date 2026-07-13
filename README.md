# R36S-PS202 Mouse Daemon

A mouse daemon for the **R36S handheld game console** (Android 4.4.2). Reads the right analog stick from `/dev/input/event0` and creates a virtual mouse device via uinput, enabling cursor control on the Android device.

## Features

- Right stick → mouse cursor with quadratic speed curve and deadzone filtering
- Hold BTN_MODE (home) for 1s to toggle mouse mode on/off
- L2/R2 → left/right click, A/B/X/Y → ENTER/BACK/MENU/HOMEPAGE
- L/R → scroll wheel
- Left stick / D-pad → arrow keys
- BTN_SELECT/BTN_START to adjust cursor speed (2.0–40.0, step 2.0)
- Volume, power, and home system keys forwarded transparently

## Build & Deploy

**Requirements:** `arm-linux-gnueabi-gcc`, ADB, rooted device with `/system` writable.

```sh
cd daemon

# Compile only
arm-linux-gnueabi-gcc -static moused.c -o moused

# Compile + push to device
./build.sh
```

## Button Mapping

| Gamepad           | Action          |
|-------------------|-----------------|
| Right stick       | Mouse cursor    |
| L2                | Left click      |
| R2                | Right click     |
| A                 | Enter           |
| B                 | Back            |
| X                 | Menu            |
| Y                 | Homepage        |
| L                 | Scroll up       |
| R                 | Scroll down     |
| D-pad / Left stick| Arrow keys      |
| Select + Start    | Adjust speed    |
| Mode (hold 1s)    | Toggle mouse    |

## Important Note

Only essential key codes are registered with the uinput device. Registering the full keyboard range causes Android to detect a "physical keyboard" and hide the on-screen IME.
