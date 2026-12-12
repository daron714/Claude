# Pocket: a life dashboard for the PSP-3000

Pocket is a homebrew app for a PSP running custom firmware (built for a PSP-3000 on 6.60 ARK-4). It can **replace the PSP's original home screen (the XMB)**. Its home screen has a clock, weather, calendar and reminders, plus apps for your games, your music (and Spotify), a TV remote and Claude.

| Home | Today |
|---|---|
| ![Home](docs/home.png) | ![Today](docs/today_focus.png) |
| **Games** | **Emulators** |
| ![Games](docs/games.png) | ![Emulators](docs/emulators.png) |
| **Music** | **Spotify (remote)** |
| ![Music](docs/music_now.png) | ![Spotify](docs/spotify.png) |
| **Remote** | **Claude** |
| ![Remote](docs/remote.png) | ![Claude](docs/claude_reply.png) |

## How it works (and why)

```
PSP (Pocket app) ──plain HTTP over home Wi-Fi──▶ Bridge (always-on computer or Raspberry Pi)
                                                   ├─ Claude API (your API key stays here)
                                                   ├─ Speech-to-text for "hold to talk" (optional)
                                                   ├─ TCL / Google TV control (network ADB)
                                                   ├─ Spotify Web API (sign-in token stays here)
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
- ✅ The music scanner passes its tests (tags, album art, ID3v1, untagged files), and the Spotify bridge code passes unit tests against a mocked Spotify.
- ⚠️ **Not yet tested on a real PSP.** These three parts need your device to confirm:
  - **Starting a game.** This calls ARK-4's own launch functions, copied step for step from ARK's built-in menu.
  - Wi-Fi connecting
  - The on-screen keyboard
  - The built-in mic
  - Music playback through the PSP's audio
  - Spotify against your real account (needs Premium, see below)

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

## Music

**Your own files.** Put music in `ms0:/MUSIC/`, the same folder the PSP's own music player uses. Folders are fine, up to 3 levels deep, and up to 3,000 tracks.

- **Formats:** MP3 and OGG. Not AAC/M4A, FLAC or anything bought with DRM. Convert those to MP3 first.
- **Albums and art:** come from the files' tags. Cover art comes from the art embedded in the file or a `cover.jpg` / `folder.jpg` next to it. Keep covers around 500 px or smaller; huge covers decode slowly on a 333 MHz CPU.
- **Untagged files** are named from the filename and grouped by folder.
- **Playing:** a mini player stays at the bottom of the Music app, and the status bar shows what's playing while you use the other apps.
- **Music stops when you start a game.** The PSP runs one program at a time, so this can't be avoided.

**Spotify.** Pocket's Spotify tab is a *remote*, like Spotify Connect in the phone app. It shows what's playing, the cover and the volume, and controls playback on your TV, speakers, phone or computer. **The PSP itself cannot play Spotify audio.** Spotify doesn't let other apps stream its music, and the PSP couldn't decode it anyway.

- It needs **Spotify Premium**. Spotify blocks remote control on free accounts.
- Something has to be playing, or recently active, on a Spotify device. Your TCL TV's Spotify app counts.

Set it up on the bridge:

1. Go to developer.spotify.com/dashboard, sign in and create an app. Any name works.
2. Add the redirect URI `http://127.0.0.1:8888/callback` and tick "Web API".
3. Copy its Client ID and Client Secret into the `[spotify]` section of `bridge/config.toml`.
4. Run `python bridge.py spotify-login` and sign in once. The token is saved in `bridge/spotify_token.json`, which only you can read. Keep it private.
5. Restart the bridge.

## Wi-Fi: if your PSP can't see or join your network

The PSP-3000's Wi-Fi is from 2008. Software can't change this, because the limit is in the radio chip itself:

| Your router uses | Can the PSP join? |
|---|---|
| 2.4 GHz, WPA2-Personal (AES) | ✅ Yes |
| WPA2/WPA3 "transition" or "mixed" mode on 2.4 GHz | ✅ Usually (it joins as WPA2) |
| WPA3-only | ❌ No |
| 5 GHz or 6 GHz only (WiFi 6E/7) | ❌ No, it can't even see them |
| 2.4 GHz with 802.11b turned off ("legacy rates" off) | ❌ No |

Pick one fix:

1. **Router setting.** Turn on a 2.4 GHz guest network with WPA2-Personal (AES), or switch 2.4 GHz to WPA2/WPA3 mixed mode, and allow 802.11b. Mesh systems (eero, Nest, Deco) often call this "legacy device" or "compatibility" mode. Be aware a guest network may block the PSP from reaching the bridge; if Pocket says the bridge is unreachable, this is why.
2. **Let the bridge host the PSP's network (recommended for a Pi).** Plug the Pi into your router with Ethernet, then run:
   ```bash
   sudo bridge/hotspot.sh up PocketNet "a-long-password"
   ```
   This creates a 2.4 GHz WPA2 network only for the PSP. Set `bridge=10.42.0.1` in the PSP's `config.txt`. The bridge still reaches the internet, Spotify and the TV through its Ethernet. Your main network stays on WPA3. As a bonus, the PSP's unencrypted traffic never crosses your main Wi-Fi. (`sudo bridge/hotspot.sh down` removes it.)
3. **A $20 travel router** set to 2.4 GHz WPA2, plugged into your router, does the same thing without a Pi.

## Controls

| Where | Controls |
|---|---|
| Home | ←/→ pick an app, × open, △ resume last game |
| Games | D-pad move, × play, L/R switch category, ○ home |
| Today | ↑/↓ move, × mark done, △ new reminder (keyboard), □ refresh, ○ home |
| Remote | D-pad = TV D-pad, × OK, ○ Back, △ Home, □ Play/Pause, R/L volume, L+R mute, SELECT power, **START** returns home |
| Music | D-pad move, × play/open, △ shuffle all, SELECT Now Playing, L/R switch to Spotify, ○ back |
| Now Playing | × play/pause, ←/→ skip, □ shuffle, △ repeat, ○ back |
| Spotify | × play/pause, ←/→ skip, ↑/↓ volume, SELECT shuffle, □ choose device, △ playlists |
| Claude | × type, **hold □ and talk**, ↑/↓ scroll, △ new chat, ○ home |
| Settings | × reconnect Wi-Fi and test the bridge, □ open ARK Recovery |

## Security

- **Keep the bridge on your home network.** Never port-forward it to the internet.
- PSP-to-bridge traffic is unencrypted, because the PSP can't do modern encryption. Anyone on your Wi-Fi could read it, including the token.
- The Anthropic API key and Spotify sign-in stay on the bridge, never on the PSP.
- Option 2 in the Wi-Fi section keeps PSP traffic off your main network entirely.

## Building from source

```bash
# Toolchain: https://github.com/pspdev/pspdev/releases (pspdev-ubuntu-latest-x86_64.tar.gz or the macOS build)
export PSPDEV=/path/to/pspdev
export PATH=$PSPDEV/bin:$PATH
cd pocket/psp && mkdir -p build && cd build
psp-cmake .. && make          # produces EBOOT.PBP
```

Code layout:
- `psp/src/main.c`: the screens and input
- `psp/src/library.c`: finding games, reading ISO, CSO and EBOOT titles and icons
- `psp/src/launch.c` and `ark_stubs.S`: starting games through ARK-4 (values match ARK-4's arkMenu)
- `psp/src/music.c`: music scanning, tags, cover art and playback
- `psp/src/gfx.c`: text and drawing
- `psp/src/net.c`: Wi-Fi, HTTP, the background request worker and the mic
- `bridge/bridge.py`: the bridge; `bridge/spotify.py`: Spotify sign-in and controls; `bridge/hotspot.sh`: the PSP Wi-Fi network

Tests: `psp/tests/run_tests.sh` builds fake game and music files and checks both scanners on a desktop. `python -m unittest discover bridge/tests` tests the Spotify code.

The font is Inter, under the SIL Open Font License (see `assets/Inter-LICENSE.txt`). The design is original, influenced by Apple's style, and uses no Apple assets.
