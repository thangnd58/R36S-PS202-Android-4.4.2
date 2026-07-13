# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

R36S-PS202 — a mouse daemon for the R36S handheld game console (Android 4.4.2). Reads right analog stick events from `/dev/input/event0` and creates a virtual mouse device via uinput, enabling mouse cursor control on the Android device.

## Build & Deploy

**Cross-compile** (requires `arm-linux-gnueabi-gcc`):
```
cd daemon && arm-linux-gnueabi-gcc -static moused.c -o moused
```

**Deploy to device** (requires ADB):
```
cd daemon && ./build.sh
```

The `build.sh` script compiles, remounts `/system` as writable, pushes the binary to `/system/bin/moused`, sets permissions, and remounts read-only.

## Code Architecture

Single-file C program (`daemon/moused.c`) — no headers, no libraries beyond POSIX/Linux:

- **uinput virtual mouse** — `create_mouse()` registers EV_KEY (mouse buttons, navigation, system keys), EV_REL (REL_X/Y for cursor, REL_WHEEL for scroll), and creates `/dev/uinput` device named "PS202 Virtual Mouse".
- **Event loop** — `main()` reads from `/dev/input/event0`, processes EV_KEY (button mapping) and EV_ABS (analog sticks, D-pad).
- **Mouse thread** — `move_thread()` runs at 10ms intervals, converts right stick position to relative mouse movement with quadratic speed curve and deadzone filtering.
- **Mode toggle** — hold BTN_MODE (home button) for 1 second to toggle mouse mode; EVIOCGRAB grabs/releases the input device exclusively.
- **Speed control** — BTN_SELECT/BTN_START adjust `current_max_speed` (range 2.0–40.0, step 2.0).
- **Button mapping** — L2/R2 → left/right click, A/B/X/Y → ENTER/BACK/MENU/HOMEPAGE, L/R → scroll wheel, left stick/D-pad → arrow keys.

**Key constraint**: only essential key codes are registered with uinput. Registering too many (e.g., the full letter key range) causes Android to detect a physical keyboard and hide the on-screen IME.
