# Pocket: handoff notes for a new Claude session

Read this first, then README.md and INSTALL.md.

## What it is
Pocket is a homebrew "iOS-style" home screen for a **PSP-3000 on 6.60 ARK-4 (Live)**:
- **On the PSP (C, SDL2):** Home (clock, weather, Up Next, Jump back in), Today, a TV remote, Claude chat (keyboard + hold-to-talk), Games, Music, Settings and a Wallpaper picker.
- **Bridge (Python):** runs on a home computer or Pi. The PSP can't do modern TLS, so the PSP talks plain HTTP over the LAN to the bridge, and the bridge calls Claude, Open-Meteo, the iCal calendar, the TCL Google TV (ADB) and Spotify.

## Layout
- `psp/src/main.c`: all screens and input. `gfx.c`: text cache, shapes and wallpaper. `net.c`: Wi-Fi, HTTP with timeouts, job queue and mic.
- `psp/src/library.c`: scans ISO/, PSP/GAME and ROMS/; sorts by console; finds RetroArch cores; keeps the title cache (`library.cache`); loads icons on a background thread.
- `psp/src/launch.c` + `ark_stubs.S`: hand-off to ARK-4 (SystemCtrlForUser NIDs) and ROM launch via a RetroArch core (argv = RetroArch EBOOT, rom).
- `psp/src/music.c`: MP3/OGG library, ID3 tags and art, SDL_mixer playback.
- `bridge/bridge.py`: HTTP server (`X-Pocket-Token`).
  - `python3 bridge.py check` tests each piece.
  - `bridge/setup.py` writes `config.toml` and the PSP's `config.txt`.
  - Other bridge files: `spotify.py`, `hotspot.sh` (2.4 GHz WPA2 access point), `install-service.sh` (systemd).
- `dist/PSP/GAME/Pocket/`: built app. `release/*.zip`: drag-and-drop packages (`./make_release.sh` rebuilds them).

## Build and test
- **PSP:** download the pspdev toolchain (github.com/pspdev/pspdev/releases), then:
  ```
  export PSPDEV=/path/to/pspdev
  export PATH=$PSPDEV/bin:$PATH
  cd psp && mkdir -p build && cd build && psp-cmake .. && make
  ```
  Output is `EBOOT.PBP`. PARAM.SFO has `MEMSIZE=1` for the full 64 MB.
- **Scanner tests:** `psp/tests/run_tests.sh` (desktop; needs SDL2 dev libraries and `pip install pycdlib pillow lameenc mutagen`). 35 checks.
- **Bridge tests:** `cd bridge && python -m unittest discover tests`.
- **Desktop simulator:** not in the repo. The previous session built one with stub PSP headers and scripted input to render screenshots. Recreate it if you need visual checks.

## Status
- Every screen was rendered and checked in the simulator. Random-input runs under ASan/UBSan were clean.
- **Not yet tested on real hardware:**
  - Wi-Fi
  - starting games through ARK-4
  - starting ROMs through RetroArch
  - the on-screen keyboard
  - the mic
  - audio playback
  - Spotify
  - TV control
- ARK-4 launcher mode: `PSP/SAVEDATA/ARK_01234/SETTINGS.TXT` line `always, launcher, on`, with Pocket copied in as `VBOOT.PBP`.

## The user
- Prefers blunt, mentor-style feedback: say what's weak, why, the better alternative, then ask a follow-up question.
- Wants drag-and-drop installs.
- Hasn't said yet whether the bridge will run on a Pi or a computer, which router/Wi-Fi they have, or which emulators they use.

## Ideas not built yet
- Photo wallpaper (blur and darken it automatically so text stays readable).
- Per-emulator ROM launching for standalone emulators.
- Dark text for light themes.
