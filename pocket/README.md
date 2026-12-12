# Pocket: a life dashboard for the PSP-3000

Pocket is a homebrew app for a PSP running custom firmware (built for a PSP-3000 on 6.60 ARK-4). It can **replace the PSP's original home screen (the XMB)**. Its home screen has a clock, weather, calendar and reminders, plus apps for your games, a TV remote and Claude.

| Home | Today |
|---|---|
| ![Home](docs/home.png) | ![Today](docs/today_focus.png) |
| **Games** | **Emulators** |
| ![Games](docs/games.png) | ![Emulators](docs/emulators.png) |
| **Remote** | **Claude** |
| ![Remote](docs/remote.png) | ![Claude](docs/claude_reply.png) |

## How it works (and why)

```
PSP (Pocket app) ──plain HTTP over home Wi-Fi──▶ Bridge (always-on computer or Raspberry Pi)
                                                   ├─ Claude API (your API key stays here)
                                                   ├─ Speech-to-text for "hold to talk" (optional)
                                                   ├─ TCL / Google TV control (network ADB)
                                                   ├─ Weather (Open-Meteo) + calendar (iCal link)
                                                   └─ Reminders (reminders.json)
```

The PSP can't do the job alone, for two reasons:

- **Encryption.** Its 2008-era network stack can't handle the TLS 1.2+ encryption that Anthropic and Google require.
- **Security.** An API key stored on a handheld is one lost PSP away from being stolen.

So the PSP only draws the screens and sends button presses. The bridge does everything else.

## Status: read this first

- ✅ The PSP app compiles to a working `EBOOT.PBP` using the official open-source PSP SDK.
- ✅ Every screen has been rendered and checked. The screenshots above come from the real UI code.
- ✅ Every bridge endpoint has been tested.
- ✅ The game library scanner passes its tests (`psp/tests/run_tests.sh`). It reads titles and icons from ISO files, compressed CSO files, PS1 games, emulators and other homebrew.
- ⚠️ **Not yet tested on a real PSP.** These three parts need your device to confirm:
  - **Starting a game.** This calls ARK-4's own launch functions, copied step for step from ARK's built-in menu.
  - Wi-Fi connecting
  - The on-screen keyboard
  - The built-in mic

  If one misbehaves, tell me what the screen shows.

## 1. Set up the bridge (do this first)

You need a computer that stays on at home: a Mac, PC or Raspberry Pi, running Python 3.11 or newer.

1. **Install it.**
   ```bash
   cd pocket/bridge
   python3 -m venv .venv && source .venv/bin/activate
   pip install -r requirements.txt
   cp config.example.toml config.toml
   ```
2. **Edit `config.toml`:**
   - Set a long random `token`. Generate one with `python3 -c "import secrets; print(secrets.token_urlsafe(16))"`.
   - Set your latitude and longitude for weather.
   - Optional: your Google Calendar's **secret iCal address**. Find it in Google Calendar under Settings → your calendar → Integrate calendar.
3. **Give it Claude access.** This uses the **Anthropic API**, which is separate from a claude.ai subscription and billed per use.
   - Easiest: run `ant auth login` to sign in with a Claude Console account.
   - Or: create an API key at console.anthropic.com and run `export ANTHROPIC_API_KEY=...`.
   - It uses Claude Opus 5.5 at low effort to keep replies fast, with automatic fallback to another model if a request is declined. A typical short exchange costs a fraction of a cent.
4. **Give the bridge a fixed IP address.** In your router, set up a "DHCP reservation" for it, so the PSP can always find it.
5. **Run it:** `python bridge.py`.
6. **Optional, voice:** run `pip install faster-whisper numpy`. Speech-to-text then runs on the bridge itself, with no extra service or cost.

## 2. Connect the TCL TV

TCL frame TVs run Google TV, and the bridge controls them over network ADB.

1. Install ADB on the bridge:
   - Mac: `brew install android-platform-tools`
   - Linux/Pi: `sudo apt install adb`
2. On the TV, turn on developer options: go to Settings → System → About and press **Android TV OS build** 7 times.
3. Go to Settings → System → Developer options and turn on **USB debugging** (some models call it **Network debugging**).
4. Put the TV's IP address in `config.toml` under `[tv]`, then restart the bridge.
5. The first time, the TV asks whether to allow debugging. Tick **Always allow** and accept.

If your TV only offers **Wireless debugging** with a pairing code, pair once from the bridge with `adb pair <tv-ip>:<port>` using the code shown on the TV. Then put the "IP address & port" it shows into `config.toml`.

**Known limits:**
- **Power turns the TV off but may not turn it back on.** Once the TV is asleep, network ADB usually goes with it.
- **Art Mode has no button yet.** There's no public ADB command for it; finding it means testing on your specific TV.

## 3. Install on the PSP

1. **Set up Wi-Fi on the PSP.** Go to Settings → Network Settings → Infrastructure Mode and save your home network.
   - The PSP needs a **2.4 GHz** network using **WPA2 / "WPA-PSK (AES)"**. It can't use WPA3 or 5 GHz.
   - If your router mixes those, create a guest 2.4 GHz network just for the PSP.
2. Copy `dist/PSP/` to the root of your memory stick, merging with the `PSP` folder that's already there.
3. On the memory stick, edit `PSP/GAME/Pocket/config.txt`:
   - Set `bridge=` to the bridge's IP address.
   - Set `token=` to the same token as `config.toml`.
4. **Load ARK-4** (your setup is "Live", so do this after every full power-off). Then open Game → Memory Stick → **Pocket**.

## 4. Make Pocket your home screen (replaces the XMB)

ARK-4 has a built-in "custom launcher" mode for exactly this. Once it's on:
- Loading ARK opens Pocket instead of the XMB.
- Quitting any game (HOME → Quit) brings you back to Pocket.

Do steps 1 and 2 first. **Once Pocket replaces the XMB, the PSP's own Settings (including Network Settings) are hidden.**

1. Confirm Pocket works normally from Game → Memory Stick, including Wi-Fi.
2. On the memory stick, open `PSP/SAVEDATA/ARK_01234/` (ARK-4's folder).
3. **Back up** the `VBOOT.PBP` that's there (ARK's own menu) by renaming it to `VBOOT_ARK.PBP`.
4. Copy `PSP/GAME/Pocket/EBOOT.PBP` into that folder and rename the copy to `VBOOT.PBP`.
5. Open `SETTINGS.TXT` in the same folder, change `always, launcher, off` to `always, launcher, on`, and save.
6. Run the ARK loader as usual. Pocket now starts instead of the XMB.

Pocket's own files (fonts, `config.txt`) still live in `PSP/GAME/Pocket/`; keep that folder. Settings shows **"Home screen: Pocket replaces the XMB"** when this mode is active.

**Getting back to the original PSP menu:**
1. In Pocket, go to Settings and press □ (**ARK Recovery**).
2. Turn off **Autoboot Launcher**.

Or set `SETTINGS.TXT` back to `off`. If anything ever goes wrong, put the backed-up `VBOOT_ARK.PBP` back as `VBOOT.PBP`.

**After updating Pocket**, copy the new `EBOOT.PBP` to `VBOOT.PBP` again.

## Your games

Pocket finds these automatically each time it opens:

| Where on the memory stick | Shows up as |
|---|---|
| `ISO/` (and one level of subfolders): `.iso`, `.cso` | **PSP** (with the game's real icon and title) |
| `ISO/`: `.zso`, `.dax`, `.jso` | **PSP** (with a placeholder icon) |
| `PSP/GAME/*/EBOOT.PBP` from a PS1 game | **PlayStation** |
| `PSP/GAME/*/EBOOT.PBP` from a PSN game | **PSP** |
| `PSP/GAME/*/EBOOT.PBP`, name looks like an emulator (NES, SNES, GBA, Genesis, MAME, N64…) | **Emulators** |
| Any other homebrew in `PSP/GAME/` | **Apps** |

On Home, press **△** to resume the last game you played.

**An honest limit on ROMs:**
- Pocket opens your emulators, but it can't start a specific ROM inside one. Each emulator has its own file browser, and most don't accept a ROM to start with.
- If there's a particular emulator you live in, tell me which one. Some can be pointed at a ROM, and I can add per-emulator support.

## Controls

| Where | Controls |
|---|---|
| Home | ←/→ pick an app, × open, △ resume last game |
| Games | D-pad move, × play, L/R switch category, ○ home |
| Today | ↑/↓ move, × mark done, △ new reminder (keyboard), □ refresh, ○ home |
| Remote | D-pad = TV D-pad, × OK, ○ Back, △ Home, □ Play/Pause, R/L volume, L+R mute, SELECT power, **START** returns home |
| Claude | × type, **hold □ and talk**, ↑/↓ scroll, △ new chat, ○ home |
| Settings | × reconnect Wi-Fi and test the bridge, □ open ARK Recovery |

## Security

- **Keep the bridge on your home network.** Never port-forward it to the internet.
- PSP-to-bridge traffic is unencrypted, because the PSP can't do modern encryption. Anyone on your Wi-Fi could read it, including the token.
- The Anthropic API key stays on the bridge, never on the PSP.

## Building from source

```bash
# Toolchain: https://github.com/pspdev/pspdev/releases (pspdev-ubuntu-latest-x86_64.tar.gz or the macOS build)
export PSPDEV=/path/to/pspdev PATH=$PSPDEV/bin:$PATH
cd pocket/psp && mkdir -p build && cd build
psp-cmake .. && make          # produces EBOOT.PBP
```

Code layout:
- `psp/src/main.c`: the screens and input
- `psp/src/library.c`: finding games, reading ISO, CSO and EBOOT titles and icons
- `psp/src/launch.c` and `ark_stubs.S`: starting games through ARK-4 (values match ARK-4's arkMenu)
- `psp/src/gfx.c`: text and drawing
- `psp/src/net.c`: Wi-Fi, HTTP, the background request worker and the mic
- `bridge/bridge.py`: the whole bridge

Tests: `psp/tests/run_tests.sh` builds fake game files and checks the scanner on a desktop.

The font is Inter, under the SIL Open Font License (see `assets/Inter-LICENSE.txt`). The design is original, influenced by Apple's style, and uses no Apple assets.
