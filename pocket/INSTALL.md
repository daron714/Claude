# Installing Pocket

About 30 minutes. You need:
- your PSP (with ARK-4 running),
- a computer that can stay on at home: a Mac, a Windows PC or a Raspberry Pi. This runs the **bridge**, which talks to Claude, the weather, your calendar, the TV and Spotify for the PSP,
- a way to copy files to the memory stick: a USB cable (PSP: Settings → USB Connection) or a card reader.

Do the parts in order. Each one ends with a check, so you know it worked before moving on.

---

## Part 1: The bridge (on your computer)

**1. Get Python 3.11 or newer.**
- Mac: `brew install python`, or the installer from python.org.
- Windows: the installer from python.org. Tick **"Add python.exe to PATH"**.
- Raspberry Pi OS: already installed.

**2. Get Pocket's files.** Download `Pocket-Bridge.zip` and unzip it somewhere permanent, for example your home folder.

**3. Install it.** Open a terminal (Windows: PowerShell) in the `bridge` folder:

```bash
python3 -m venv .venv
source .venv/bin/activate          # Windows: .venv\Scripts\activate
pip install -r requirements.txt
```

**4. Sign it in to Claude.** The bridge uses the **Anthropic API**, which is separate from a claude.ai Pro subscription and billed per use. A short chat costs a fraction of a cent. Either:
- run `ant auth login` and sign in with a Claude Console account, **or**
- create an API key at console.anthropic.com and set `ANTHROPIC_API_KEY` to it. On a Raspberry Pi running the bridge as a service (step 8), put `ANTHROPIC_API_KEY=...` in a file called `bridge.env` next to `bridge.py`.

**5. Run the setup.**

```bash
python3 setup.py
```

It asks for your city (for weather), °F or °C, and optionally your TV's IP and your Google Calendar's secret iCal address. Then it:
- writes `config.toml`,
- makes a random password (the "token") that the PSP and the bridge share,
- shows the lines the PSP needs. Leave this window open for Part 2.

**6. Give the computer a fixed address.** In your router's settings, find "DHCP reservation" (sometimes "static lease" or "reserved IP") and reserve the address setup.py showed. Otherwise your router may change it one day and the PSP will lose the bridge.

**7. Check it.**

```bash
python3 bridge.py check
```

Every line should be ✓ or "not set up (optional)". Fix any ✗ (each one says how), then start the bridge:

```bash
python3 bridge.py
```

Leave it running. Stop it with Ctrl+C.

**8. Recommended: start the bridge automatically (Raspberry Pi / Linux).**

```bash
sudo ./install-service.sh
```

The bridge now starts on boot and restarts itself if it crashes. Use `journalctl -u pocket-bridge -f` to see what it's doing. On a Mac or PC, keep the terminal open and stop the computer from sleeping while you use Pocket.

✅ **Part 1 works when** `bridge.py check` shows ✓ for Config and Claude.

---

## Part 2: The PSP

**1. Wi-Fi.** On the PSP, go to Settings → Network Settings → Infrastructure Mode → New Connection.
- Pick your network.
- Security must be **WPA2-PSK (AES)**, and the network must be **2.4 GHz**.
- Address settings: **Easy**.
- Save it. If it's the first saved connection, it's number 1.

If the PSP can't see your network or won't connect, your router is probably WPA3-only or 5 GHz-only. See "Wi-Fi" in the README: a router setting usually fixes it, or the Raspberry Pi can host a network just for the PSP (`sudo ./hotspot.sh up`).

**2. Copy Pocket onto the memory stick.** Connect the PSP over USB (or use a card reader) and unzip `Pocket-PSP.zip` onto the **root** of the memory stick. When asked, choose **merge** or **replace**; it only adds files. You get:
- `PSP/GAME/Pocket/`: the app,
- `ISO/`, `MUSIC/` and `ROMS/` with a folder for each console, ready for your games and music.

**3. Point it at the bridge.** Do either one:
- If setup.py is still waiting, type the memory stick's location (Windows: e.g. `E:\`, Mac: e.g. `/Volumes/Untitled`) and it writes `config.txt` for you.
- Or open `PSP/GAME/Pocket/config.txt` and type in the four lines setup.py showed: `bridge=`, `port=`, `token=` and `profile=`. Use your Wi-Fi slot number from step 1 for `profile=`.

**4. Start it.**
- Load ARK-4 the way you always do. Your setup is "Live", so this is needed after every full power-off.
- Open Game → Memory Stick → **Pocket**.

**5. Check it.** Open **Settings** in Pocket's dock:
- **Wi-Fi** should show an address, like `192.168.1.73`, in green.
- **Bridge status** should say **Connected** in green. If not, press × to reconnect and test, and read what it says.
- Open **Today**. You should see the weather.
- Open **Claude** and ask something.

✅ **Part 2 works when** Settings shows Bridge status: Connected.

---

## Part 3: Your games, ROMs and music

Copy them over USB, the same way as before. Pocket finds everything by itself the next time it opens.

| What | Where on the memory stick |
|---|---|
| PSP games (`.iso`, `.cso`) | `ISO/` (subfolders are fine) |
| PS1 games, emulators, homebrew | `PSP/GAME/<name>/EBOOT.PBP` (where you already have them) |
| ROMs | `ROMS/<console>/`, e.g. `ROMS/SNES/`, `ROMS/Game Boy Advance/` |
| Music (`.mp3`, `.ogg`) | `MUSIC/` (album folders are fine) |

**To play ROMs straight from Pocket, install RetroArch for PSP:**
1. Download it from retroarch.com (Platforms → PlayStation Portable).
2. Copy its `RetroArch` folder (the one with `EBOOT.PBP` and `cores/` inside) into `PSP/GAME/`.

In each console's list, Pocket shows which emulator a game will use ("Plays in gpsp").

The first time you open **Games** with a big collection, Pocket reads every ISO, and that can take a minute. After that it starts quickly.

✅ **Part 3 works when** a PSP game, a PS1 game and a ROM each start from Pocket, and quitting each one (HOME → Quit) brings you back.

---

## Part 4: Make Pocket your home screen (optional)

Only do this once Part 3 has passed. Pocket then opens instead of the PSP's original menu (the XMB), and quitting any game returns to Pocket.

1. On the memory stick, open `PSP/SAVEDATA/ARK_01234/` (ARK-4's folder).
2. **Back up ARK's own menu:** rename `VBOOT.PBP` to `VBOOT_ARK.PBP`.
3. Copy `PSP/GAME/Pocket/EBOOT.PBP` into this folder and rename the copy to `VBOOT.PBP`.
4. Open `SETTINGS.TXT` in this folder. Change `always, launcher, off` to `always, launcher, on` and save.
5. Load ARK-4. Pocket opens. Its Settings screen shows **"Home screen: Pocket replaces the XMB"**.

Keep the `PSP/GAME/Pocket/` folder: Pocket's fonts and `config.txt` live there.

**Getting the original menu back:**
- **Normally:** in Pocket, go to Settings → □ (ARK Recovery) and turn off **Autoboot Launcher**.
- **If anything goes wrong:** hold the power switch up for a few seconds until the PSP turns off, then turn it on. Because ARK-4 is "Live" on your PSP, a full restart always comes back to the normal PSP menu, with no custom firmware loaded. Connect USB from there, delete `VBOOT.PBP` and rename `VBOOT_ARK.PBP` back to `VBOOT.PBP`. **You can't get stuck.**

**When you update Pocket,** copy only the new `EBOOT.PBP` into `PSP/GAME/Pocket/` (re-unzipping everything would reset `config.txt`). If Pocket is your home screen, copy it over `VBOOT.PBP` too.

---

## Optional extras

All of these are in the README:
- **TV remote:** the "Connect the TCL TV" section. It needs `adb` on the bridge and debugging turned on in the TV.
- **Spotify remote** (needs Premium): the "Music" section.
- **Hold-to-talk to Claude:** run `pip install faster-whisper numpy` on the bridge, then uncomment `whisper_model` in `config.toml`.

## If something's wrong

| You see | Do this |
|---|---|
| Settings: Wi-Fi "Couldn't connect", or "Wi-Fi is off" | Check `profile=` matches your saved Wi-Fi slot. Check the network is 2.4 GHz WPA2. |
| Bridge status: "Can't reach the bridge" | Is `bridge.py` running? Does `bridge=` match the address `bridge.py check` prints? Are the PSP and the computer on the same network? (Guest networks often block this.) |
| Bridge status: "Token mismatch (check config.txt)" | `token=` in `config.txt` must match `token` in `config.toml` exactly. |
| Claude: "isn't signed in" | On the bridge: `ant auth login`, or set `ANTHROPIC_API_KEY`. |
| A ROM says "Nothing installed can play…" | Install RetroArch for PSP (Part 3). |
| A `.zip` ROM doesn't show up | Put it in a folder named after its console, e.g. `ROMS/Arcade/`. |
| Weather is missing | Run `python3 bridge.py check` on the bridge. |
