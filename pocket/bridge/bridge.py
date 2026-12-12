"""
Pocket bridge: the home server your PSP talks to.

The PSP-3000 can't speak modern HTTPS, so it sends plain HTTP on your home
network to this server, which does the real work:

  * Claude (Anthropic API key stays here, never on the PSP)
  * Voice -> text (optional, faster-whisper) for "hold to talk"
  * TCL / Google TV control over network ADB
  * Weather (Open-Meteo, no key) and today's calendar (private iCal URL)
  * A simple reminders list stored in reminders.json

Responses are plain text with tab-separated fields so the PSP doesn't need a
JSON parser.
"""

from __future__ import annotations

import datetime as dt
import json
import logging
import subprocess
import threading
import tomllib
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, ThreadingHTTPServer
from pathlib import Path
from zoneinfo import ZoneInfo

import anthropic

from spotify import Spotify, SpotifyError

HERE = Path(__file__).resolve().parent
CFG = tomllib.loads((HERE / "config.toml").read_text())
TZ = ZoneInfo(CFG.get("timezone", "America/Los_Angeles"))
TOKEN = CFG["token"]
log = logging.getLogger("pocket")
logging.basicConfig(level=logging.INFO, format="%(asctime)s %(levelname)s %(message)s")

# --------------------------------------------------------------------------
# Claude
# --------------------------------------------------------------------------
MODEL = "claude-opus-5-5"
SYSTEM = (
    "You are Claude, running as a personal assistant on the user's PlayStation Portable. "
    "Your reply is shown on a 480x272 screen in a chat bubble, so: plain text only, no "
    "markdown, no bullet symbols, no headings. Keep answers short (usually under 80 words) "
    "unless the user asks for more. Be warm and direct."
)
claude = anthropic.Anthropic()          # reads ANTHROPIC_API_KEY (or an `ant auth login` profile)
history: list[dict] = []
history_lock = threading.Lock()
MAX_TURNS = 20                          # keep the last N user/assistant pairs


def ask_claude(text: str) -> str:
    with history_lock:
        history.append({"role": "user", "content": text})
        try:
            resp = claude.beta.messages.create(
                model=MODEL,
                max_tokens=16000,
                system=SYSTEM,
                messages=history,
                output_config={"effort": "low"},       # quick chat replies; raise for harder questions
                betas=["server-side-fallback-2026-07-01"],
                fallbacks="default",                   # re-run on another model if this one declines
            )
        except anthropic.AuthenticationError:
            history.pop()
            return "The bridge's Anthropic API key is missing or invalid."
        except anthropic.RateLimitError:
            history.pop()
            return "Claude is rate-limited right now. Try again in a minute."
        except anthropic.APIConnectionError:
            history.pop()
            return "The bridge can't reach Anthropic. Check its internet connection."
        except anthropic.APIStatusError as e:
            history.pop()
            log.exception("Claude API error")
            return f"Claude API error {e.status_code}."

        if resp.stop_reason == "refusal":
            history.pop()
            return "Claude couldn't help with that one."

        # Keep the full content (including thinking blocks) so the conversation stays valid.
        history.append({"role": "assistant", "content": resp.content})
        while len(history) > MAX_TURNS * 2:
            del history[:2]
        answer = "".join(b.text for b in resp.content if b.type == "text").strip()
        return answer or "(no reply)"


def reset_claude() -> None:
    with history_lock:
        history.clear()


# --------------------------------------------------------------------------
# Voice (optional)
# --------------------------------------------------------------------------
_whisper = None


def transcribe(pcm: bytes, rate: int = 11025) -> str | None:
    global _whisper
    try:
        import numpy as np
        from faster_whisper import WhisperModel
    except ImportError:
        return None
    if _whisper is None:
        _whisper = WhisperModel(CFG.get("whisper_model", "base.en"), device="cpu", compute_type="int8")
    audio = np.frombuffer(pcm, dtype="<i2").astype(np.float32) / 32768.0
    # Whisper wants 16 kHz; the PSP mic records at 11025 Hz.
    n_out = int(len(audio) * 16000 / rate)
    audio16 = np.interp(np.linspace(0, len(audio), n_out, endpoint=False), np.arange(len(audio)), audio).astype(np.float32)
    segments, _ = _whisper.transcribe(audio16, language="en", vad_filter=True)
    return " ".join(s.text.strip() for s in segments).strip()


# --------------------------------------------------------------------------
# TV (Google TV based TCL sets, via network ADB)
# --------------------------------------------------------------------------
TV = CFG.get("tv", {})
TV_ADDR = f"{TV.get('ip', '')}:{TV.get('adb_port', 5555)}"
KEYS = {
    "up": "KEYCODE_DPAD_UP", "down": "KEYCODE_DPAD_DOWN", "left": "KEYCODE_DPAD_LEFT",
    "right": "KEYCODE_DPAD_RIGHT", "ok": "KEYCODE_DPAD_CENTER", "back": "KEYCODE_BACK",
    "home": "KEYCODE_HOME", "playpause": "KEYCODE_MEDIA_PLAY_PAUSE",
    "volup": "KEYCODE_VOLUME_UP", "voldown": "KEYCODE_VOLUME_DOWN",
    "mute": "KEYCODE_VOLUME_MUTE", "power": "KEYCODE_POWER",
}
adb_lock = threading.Lock()


def _adb(*args: str, timeout: float = 4) -> subprocess.CompletedProcess:
    return subprocess.run(["adb", *args], capture_output=True, text=True, timeout=timeout)


def tv_key(name: str) -> tuple[int, str]:
    if not TV.get("ip"):
        return 503, "Set tv.ip in the bridge's config.toml"
    code = KEYS.get(name)
    if not code:
        return 404, "Unknown key"
    with adb_lock:
        try:
            r = _adb("-s", TV_ADDR, "shell", "input", "keyevent", code)
            if r.returncode != 0 or "error" in (r.stderr or "").lower():
                _adb("connect", TV_ADDR)            # reconnect once (TV slept, IP lease, etc.)
                r = _adb("-s", TV_ADDR, "shell", "input", "keyevent", code)
            if r.returncode != 0:
                msg = (r.stderr or r.stdout).strip().splitlines()
                if msg and "unauthorized" in msg[-1]:
                    return 502, "Allow USB debugging on the TV"
                return 502, "TV not responding"
        except FileNotFoundError:
            return 500, "adb isn't installed on the bridge"
        except subprocess.TimeoutExpired:
            return 504, "TV timed out"
    return 200, "ok"


# --------------------------------------------------------------------------
# Today: weather, calendar, reminders
# --------------------------------------------------------------------------
WMO = {0: "Clear", 1: "Mostly clear", 2: "Partly cloudy", 3: "Cloudy", 45: "Fog", 48: "Fog",
       51: "Drizzle", 53: "Drizzle", 55: "Drizzle", 61: "Rain", 63: "Rain", 65: "Heavy rain",
       71: "Snow", 73: "Snow", 75: "Heavy snow", 80: "Showers", 81: "Showers", 82: "Heavy showers",
       95: "Thunderstorms", 96: "Thunderstorms", 99: "Thunderstorms"}
_cache: dict[str, tuple[float, object]] = {}


def cached(key: str, ttl: float, fn):
    now = dt.datetime.now().timestamp()
    hit = _cache.get(key)
    if hit and now - hit[0] < ttl:
        return hit[1]
    val = fn()
    _cache[key] = (now, val)
    return val


def weather() -> str | None:
    loc = CFG.get("location")
    if not loc:
        return None
    unit = CFG.get("units", "fahrenheit")

    def fetch():
        q = urllib.parse.urlencode({
            "latitude": loc["lat"], "longitude": loc["lon"], "current": "temperature_2m,weather_code",
            "daily": "temperature_2m_max,temperature_2m_min", "temperature_unit": unit,
            "timezone": str(TZ), "forecast_days": 1,
        })
        with urllib.request.urlopen(f"https://api.open-meteo.com/v1/forecast?{q}", timeout=6) as r:
            d = json.load(r)
        cur, day = d["current"], d["daily"]
        return (f"weather\t{round(cur['temperature_2m'])}°\t{WMO.get(cur['weather_code'], '—')}\t"
                f"H {round(day['temperature_2m_max'][0])}°  L {round(day['temperature_2m_min'][0])}°")
    try:
        return cached("weather", 600, fetch)
    except Exception:
        log.exception("weather failed")
        return None


def events() -> list[str]:
    url = CFG.get("calendar_ics_url")
    if not url:
        return []

    def fetch():
        import icalendar
        import recurring_ical_events
        with urllib.request.urlopen(url, timeout=8) as r:
            cal = icalendar.Calendar.from_ical(r.read())
        now = dt.datetime.now(TZ)
        end = now.replace(hour=23, minute=59, second=59)
        out = []
        for ev in recurring_ical_events.of(cal).between(now, end):
            start = ev.get("DTSTART").dt
            if isinstance(start, dt.datetime):
                start = start.astimezone(TZ)
                label = start.strftime("%-I:%M %p")
            else:
                label = "All day"
                start = dt.datetime.combine(start, dt.time.min, TZ)
            title = str(ev.get("SUMMARY", "Busy")).replace("\t", " ").replace("\n", " ")
            out.append((start, f"event\t{label}\t{title[:80]}"))
        return [line for _, line in sorted(out)]
    try:
        return cached("events", 300, fetch)
    except Exception:
        log.exception("calendar failed")
        return []


REMINDERS = HERE / "reminders.json"
rem_lock = threading.Lock()


def load_reminders() -> list[dict]:
    if REMINDERS.exists():
        return json.loads(REMINDERS.read_text())
    return []


def save_reminders(items: list[dict]) -> None:
    REMINDERS.write_text(json.dumps(items, indent=2))


def today_text() -> str:
    lines = []
    w = weather()
    if w:
        lines.append(w)
    lines += events()
    with rem_lock:
        items = load_reminders()
    # open items first, then the five most recent done ones
    open_ = [i for i in items if not i["done"]]
    done = [i for i in items if i["done"]][-5:]
    for i in open_ + done:
        lines.append(f"todo\t{i['id']}\t{int(i['done'])}\t{i['text'][:90]}")
    return "\n".join(lines) + "\n"


# --------------------------------------------------------------------------
# Spotify (remote control, see spotify.py)
# --------------------------------------------------------------------------
spotify = Spotify(CFG.get("spotify", {}), HERE / "spotify_token.json")


def spotify_call(fn, *args) -> tuple[int, str]:
    if not spotify.configured:
        return 503, "Spotify isn't set up on the bridge yet (see README: Spotify)."
    try:
        return 200, fn(*args)
    except SpotifyError as e:
        return e.status, e.message


# --------------------------------------------------------------------------
# HTTP
# --------------------------------------------------------------------------
class Handler(BaseHTTPRequestHandler):
    protocol_version = "HTTP/1.0"

    def _send(self, code: int, text: str | bytes, ctype: str = "text/plain; charset=utf-8") -> None:
        body = text.encode("utf-8") if isinstance(text, str) else text
        self.send_response(code)
        self.send_header("Content-Type", ctype)
        self.send_header("Content-Length", str(len(body)))
        self.end_headers()
        self.wfile.write(body)

    def _authed(self) -> bool:
        if self.headers.get("X-Pocket-Token") != TOKEN:
            self._send(401, "Bad token")
            return False
        return True

    def _body(self) -> bytes:
        n = int(self.headers.get("Content-Length") or 0)
        return self.rfile.read(n) if n > 0 else b""

    def do_GET(self):
        if not self._authed():
            return
        url = urllib.parse.urlparse(self.path)
        q = urllib.parse.parse_qs(url.query)
        p = url.path
        if p == "/ping":
            return self._send(200, "pong")
        if p == "/today":
            return self._send(200, today_text())
        if p.startswith("/tv/"):
            code, msg = tv_key(p[4:])
            return self._send(code, msg)
        if p == "/todo/toggle":
            rid = int(q.get("id", ["-1"])[0])
            with rem_lock:
                items = load_reminders()
                for i in items:
                    if i["id"] == rid:
                        i["done"] = not i["done"]
                save_reminders(items)
            return self._send(200, "ok")
        if p == "/claude/reset":
            reset_claude()
            return self._send(200, "ok")
        if p.startswith("/spotify/"):
            return self._spotify(p[len("/spotify/"):], q)
        self._send(404, "Not found")

    def _spotify(self, action: str, q: dict):
        idx = int(q.get("i", ["-1"])[0])
        if action == "now":
            return self._send(*spotify_call(spotify.now))
        if action == "art":
            try:
                data = spotify.art() if spotify.configured else b""
            except Exception:
                data = b""
            return self._send(200 if data else 404, data or "no art", "image/jpeg")
        if action.startswith("cmd/"):
            return self._send(*spotify_call(spotify.command, action[4:]))
        if action == "devices":
            return self._send(*spotify_call(spotify.list_devices))
        if action == "transfer":
            return self._send(*spotify_call(spotify.transfer, idx))
        if action == "playlists":
            return self._send(*spotify_call(spotify.list_playlists))
        if action == "playlist":
            return self._send(*spotify_call(spotify.play_playlist, idx))
        self._send(404, "Not found")

    def do_POST(self):
        if not self._authed():
            return
        p = urllib.parse.urlparse(self.path).path
        body = self._body()
        if p == "/claude/ask":
            text = body.decode("utf-8", "replace").strip()
            return self._send(200, ask_claude(text) if text else "Say something first.")
        if p == "/claude/voice":
            heard = transcribe(body)
            if heard is None:
                return self._send(501, "Voice needs faster-whisper on the bridge (pip install faster-whisper).")
            if not heard:
                return self._send(422, "I didn't catch that. Try again closer to the mic.")
            return self._send(200, heard + "\n" + ask_claude(heard))
        if p == "/todo/add":
            text = body.decode("utf-8", "replace").strip().replace("\t", " ")[:90]
            if text:
                with rem_lock:
                    items = load_reminders()
                    items.append({"id": max((i["id"] for i in items), default=0) + 1, "text": text, "done": False})
                    save_reminders(items)
            return self._send(200, "ok")
        self._send(404, "Not found")

    def log_message(self, fmt, *args):
        log.info("%s %s", self.address_string(), fmt % args)


def main() -> None:
    host, port = CFG.get("host", "0.0.0.0"), int(CFG.get("port", 8765))
    if TV.get("ip"):
        try:
            _adb("connect", TV_ADDR)
        except FileNotFoundError:
            log.warning("adb not found: TV remote will not work")
    log.info("Pocket bridge on http://%s:%d", host, port)
    ThreadingHTTPServer((host, port), Handler).serve_forever()


if __name__ == "__main__":
    import sys
    if len(sys.argv) > 1 and sys.argv[1] == "spotify-login":
        spotify.login()
    else:
        main()
