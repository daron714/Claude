# Pocket: a life dashboard for the PSP-3000

Pocket is a homebrew app for a PSP running custom firmware (built for a PSP-3000 on 6.60 ARK-4). It can **replace the PSP's original home screen (the XMB)**. Its home screen has a clock, weather, calendar and reminders, plus apps for your games, your music (and Spotify), a TV remote and Claude.

| Home | Today |
|---|---|
| ![Home](docs/home.png) | ![Today](docs/today_focus.png) |
| **Games** | **A console** |
| ![Games](docs/games.png) | ![NES](docs/games_console.png) |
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
- ✅ The game library scanner passes its tests (`psp/tests/run_tests.sh`). It reads titles and icons from ISO files, compressed CSO files, PS1 games, emulators and other homebrew, sorts ROMs by console (by extension and by folder name), finds RetroArch cores, loads box art, and reuses its cache on the next start.
- ✅ The music scanner passes its tests (tags, album art, ID3v1, untagged files), and the Spotify bridge code passes unit tests against a mocked Spotify.
- ⚠️ **Not yet tested on a real PSP.** These parts need your device to confirm:
  - **Starting a game.** This calls ARK-4's own launch functions, copied step for step from ARK's built-in menu.
  - **Starting a ROM in RetroArch.** This hands RetroArch the ROM the same way RetroArch passes one between its own cores.
  - How long the first scan takes with your full collection
  - Wi-Fi connecting
  - The on-screen keyboard
  - The built-in mic
  - Music playback through the PSP's audio
  - Spotify against your real account (needs Premium, see below)

  If one misbehaves, tell me what the screen shows.

## Install

**Follow [INSTALL.md](INSTALL.md).** It's one checklist covering the bridge, the PSP, your games and making Pocket the home screen, with a check at the end of each part. In short:

1. On your computer, in `bridge/`: install the requirements, run `python3 setup.py`, then `python3 bridge.py check` and `python3 bridge.py`.
2. Unzip `Pocket-PSP.zip` onto the memory stick and let setup.py write `config.txt`.
3. Load ARK-4 and open Pocket from Game → Memory Stick.

## Connect the TCL TV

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

## Your games

Pocket reads your memory stick (an SD card in an adapter counts as the memory stick) and sorts everything by console. **Games** opens with **Recently Played** (your last 20) and a card for each console. Open a console to see its whole library:

- **PSP, PlayStation, Emulators and Apps** are shown as icon grids.
- **Every other console** is an A–Z list with box art beside it, which is much faster to get through when you have hundreds of ROMs. **←/→** jump a letter, and **L/R** move to the next console.

| Put this on the memory stick | It shows up under |
|---|---|
| `ISO/` (plus one level of subfolders): `.iso` `.cso` `.zso` `.dax` `.jso` | **PSP** (`.iso` and `.cso` show their real icon) |
| `PSP/GAME/*/EBOOT.PBP` from a PS1 game | **PlayStation** |
| `PSP/GAME/*/EBOOT.PBP` from a PSN game | **PSP** |
| `PSP/GAME/*/EBOOT.PBP` whose name looks like an emulator | **Emulators** |
| Other homebrew in `PSP/GAME/` | **Apps** |
| ROMs in `ROMS/` (up to 4 folders deep) or inside an emulator's own folder | **Their console** (see below) |

**How Pocket tells consoles apart:**
- **By file extension:**
  - NES: `.nes` `.fds`
  - SNES: `.sfc` `.smc`
  - N64: `.n64` `.z64` `.v64`
  - Game Boy: `.gb`, Game Boy Color: `.gbc`, Game Boy Advance: `.gba`
  - Genesis: `.md` `.gen` `.smd`
  - Master System: `.sms`, Game Gear: `.gg`
  - TurboGrafx-16: `.pce`
  - Neo Geo Pocket: `.ngp` `.ngc`
  - WonderSwan: `.ws` `.wsc`
  - Atari 2600: `.a26`, Atari 7800: `.a78`, Lynx: `.lnx`
- **By folder name:** `.zip`, `.7z`, `.bin` and `.rom` could be anything, so Pocket uses the name of the folder they're in. Names like `ROMS/Arcade/`, `ROMS/Genesis/`, `ROMS/Game Boy Advance/` or RetroArch-style `Nintendo - Super Nintendo Entertainment System` all work. **A `.zip` that isn't in a named console folder is skipped**, so keep one folder per console.
- **Titles:** names are tidied, so "Super Game (USA) (Rev 1) [!].sfc" shows as "Super Game".

**Box art for ROMs (optional).** Either:
- put a `.png` or `.jpg` with the same name next to the ROM, or
- use RetroArch's thumbnail packs in `PSP/RETROARCH/THUMBNAILS/<system>/Named_Boxarts/`.

Keep images around 300 px or smaller. Big images load slowly.

**Playing ROMs: install RetroArch.** Pocket opens ROMs **directly** in RetroArch for PSP. It finds RetroArch in `PSP/GAME/` and picks the best PSP core for each console:

| Console | Core used (first one installed) |
|---|---|
| NES | fceumm, nestopia, quicknes |
| SNES | snes9x2002, snes9x2005, snes9x2010, snes9x |
| Game Boy / Color | gambatte, gearboy, tgbdual |
| GBA | gpsp, mgba |
| Genesis / Master System / Game Gear | picodrive, genesis_plus_gx |
| TurboGrafx-16 | mednafen_pce_fast |
| Neo Geo Pocket / WonderSwan | mednafen_ngp / mednafen_wswan |
| Atari 2600 / 7800 / Lynx | stella / prosystem / handy |
| Arcade | fbalpha2012, fbneo, mame2003, mame2000 |

When you quit RetroArch, ARK brings you back to Pocket.

**Pocket keeps a few RetroArch settings right for the PSP.** Before it starts a core it sets:
- **SNES** (snes9x2002 / snes9x2005): frameskip **Auto**. If the PSP falls behind it skips a frame, so the game and its sound stay at full speed instead of the whole game slowing down. snes9x2002 is first because it's the only SNES core that holds full speed in most games on a PSP. Games with extra chips (Star Fox, Super Mario RPG) are still too heavy for any PSP core.
- **GBA** (gpSP): colour correction and interframe blending **off**, dynarec **on**.
- **Everywhere:** rewind and run-ahead **off** if they were on. They roughly double the work per frame.

Only those settings change. To stop it, put `tune_retroarch=off` in `config.txt`.

- **No core for a console, but an emulator for it is installed** (say DaedalusX64 for N64): Pocket opens that emulator and tells you which game to pick from its menu.
- **No emulator at all:** Pocket tells you what to install.
- **Choosing your own emulator for a console:** in a console's list, press **□ (Play with)** and pick a core or emulator. Pocket remembers it for that console (in `emulators.txt`); pick **Automatic** to go back. You can also add a line like `emu.gba=ms0:/PSP/GAME/MyGBA/EBOOT.PBP` to `config.txt`. Pocket passes the ROM path to that EBOOT. Only some standalone emulators read it; the rest just open their menu.

**PS1 games** must be EBOOTs (PSP/GAME); `.bin/.cue` PS1 discs aren't playable on a PSP without converting them first.

**Speed:** the first scan reads every ISO, which takes a while with a big collection. After that, titles come from `library.cache` in Pocket's folder, so later startups only list the folders. Icons and box art load in the background as you scroll.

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
| Games | ↑/↓/←/→ between Recently Played and consoles, × play / open, ○ home |
| A console | ↑/↓ move, ←/→ jump a letter (lists), × play, □ Play with (choose the emulator), L/R previous/next console, ○ back |
| Today | ↑/↓ move, × mark done, △ new reminder (keyboard), □ refresh, ○ home |
| Remote | D-pad = TV D-pad, × OK, ○ Back, △ Home, □ Play/Pause, R/L volume, L+R mute, SELECT power, **START** returns home |
| Music | D-pad move, × play/open, △ shuffle all, SELECT Now Playing, L/R switch to Spotify, ○ back |
| Now Playing | × play/pause, ←/→ skip, □ shuffle, △ repeat, ○ back |
| Spotify | × play/pause, ←/→ skip, ↑/↓ volume, SELECT shuffle, □ choose device, △ playlists |
| Claude | × type, **hold □ and talk**, ↑/↓ scroll, △ new chat, ○ home |
| Settings | × reconnect Wi-Fi and test the bridge, △ wallpaper, □ open ARK Recovery |
| Wallpaper | ←/→ pick one of 8 or **Custom** (live preview). In Custom, ↑/↓ choose Background, Glow 1, Glow 2 or Brightness, and ←/→ change it. × save, ○ cancel |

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
- `psp/src/library.c`: finding games and ROMs, sorting by console, RetroArch cores, the title cache, background icon loading
- `psp/src/launch.c` and `ark_stubs.S`: starting games through ARK-4 (values match ARK-4's arkMenu), and ROMs through RetroArch the same way RetroArch switches cores
- `psp/src/music.c`: music scanning, tags, cover art and playback
- `psp/src/gfx.c`: text and drawing
- `psp/src/net.c`: Wi-Fi, HTTP, the background request worker and the mic
- `bridge/bridge.py`: the bridge; `bridge/spotify.py`: Spotify sign-in and controls; `bridge/hotspot.sh`: the PSP Wi-Fi network

Release zips: `./make_release.sh` builds `release/Pocket-PSP.zip` and `release/Pocket-Bridge.zip`.

Tests: `psp/tests/run_tests.sh` builds fake game and music files and checks both scanners on a desktop. `python -m unittest discover bridge/tests` tests the Spotify code.

The font is Inter, under the SIL Open Font License (see `assets/Inter-LICENSE.txt`). The design is original, influenced by Apple's style, and uses no Apple assets.
