"""
Spotify Connect remote for Pocket, using Spotify's official Web API.

Spotify doesn't allow third-party devices to stream its audio, so the PSP
can't play Spotify itself. What it can do is everything a Spotify remote
does: show what's playing, play/pause/skip, change volume and shuffle,
start a playlist, and move playback between your devices (phone, computer,
speakers, or the Spotify app on your TV).

Playback control needs Spotify Premium (Spotify's rule, not ours).

One-time setup: see the README ("Spotify"), then run
    python bridge.py spotify-login
"""

from __future__ import annotations

import base64
import json
import secrets
import threading
import time
import urllib.error
import urllib.parse
import urllib.request
from http.server import BaseHTTPRequestHandler, HTTPServer
from pathlib import Path

SCOPES = "user-read-playback-state user-modify-playback-state user-read-currently-playing playlist-read-private"
API = "https://api.spotify.com/v1"
TOKEN_URL = "https://accounts.spotify.com/api/token"


class SpotifyError(Exception):
    def __init__(self, status: int, message: str):
        super().__init__(message)
        self.status = status
        self.message = message


class Spotify:
    def __init__(self, cfg: dict, token_path: Path):
        self.client_id = cfg.get("client_id", "")
        self.client_secret = cfg.get("client_secret", "")
        self.redirect_uri = cfg.get("redirect_uri", "http://127.0.0.1:8888/callback")
        self.token_path = token_path
        self.lock = threading.Lock()
        self.token: dict = json.loads(token_path.read_text()) if token_path.exists() else {}
        self.last_state: dict | None = None
        self.playlists: list[dict] = []
        self.devices: list[dict] = []
        self.art_url = ""
        self.art_bytes = b""

    # ---------- auth ----------
    @property
    def configured(self) -> bool:
        return bool(self.client_id and self.client_secret)

    @property
    def linked(self) -> bool:
        return bool(self.token.get("refresh_token"))

    def _token_request(self, form: dict) -> dict:
        basic = base64.b64encode(f"{self.client_id}:{self.client_secret}".encode()).decode()
        req = urllib.request.Request(TOKEN_URL, data=urllib.parse.urlencode(form).encode(),
                                     headers={"Authorization": f"Basic {basic}",
                                              "Content-Type": "application/x-www-form-urlencoded"})
        with urllib.request.urlopen(req, timeout=10) as r:
            return json.load(r)

    def _save(self, data: dict) -> None:
        if "refresh_token" not in data and "refresh_token" in self.token:
            data["refresh_token"] = self.token["refresh_token"]   # Spotify may not resend it
        data["expires_at"] = time.time() + int(data.get("expires_in", 3600)) - 60
        self.token = data
        self.token_path.write_text(json.dumps(data))
        self.token_path.chmod(0o600)

    def _access_token(self) -> str:
        if not self.linked:
            raise SpotifyError(503, "Spotify isn't linked yet. Run: python bridge.py spotify-login")
        if time.time() >= self.token.get("expires_at", 0):
            try:
                self._save(self._token_request({"grant_type": "refresh_token",
                                                "refresh_token": self.token["refresh_token"]}))
            except urllib.error.HTTPError:
                raise SpotifyError(503, "Spotify sign-in expired. Run: python bridge.py spotify-login")
        return self.token["access_token"]

    def login(self) -> None:
        """Interactive one-time sign-in (run from a terminal on the bridge)."""
        if not self.configured:
            print("Add [spotify] client_id and client_secret to config.toml first (see README).")
            return
        state = secrets.token_urlsafe(12)
        url = "https://accounts.spotify.com/authorize?" + urllib.parse.urlencode({
            "client_id": self.client_id, "response_type": "code", "redirect_uri": self.redirect_uri,
            "scope": SCOPES, "state": state})
        got: dict = {}

        class Catch(BaseHTTPRequestHandler):
            def do_GET(self):
                q = urllib.parse.parse_qs(urllib.parse.urlparse(self.path).query)
                got.update({k: v[0] for k, v in q.items()})
                self.send_response(200); self.end_headers()
                self.wfile.write(b"Pocket is linked to Spotify. You can close this tab.")

            def log_message(self, *a):
                pass

        parsed = urllib.parse.urlparse(self.redirect_uri)
        server = None
        try:
            server = HTTPServer((parsed.hostname or "127.0.0.1", parsed.port or 8888), Catch)
            threading.Thread(target=server.handle_request, daemon=True).start()
        except OSError:
            pass

        print("\n1. Open this link and approve access:\n\n   " + url + "\n")
        print("2. If the browser is on THIS computer, it finishes by itself.")
        print("   If it's on another device, the last page won't load. That's expected:")
        print("   copy the full address from its address bar and paste it here.\n")
        while "code" not in got:
            try:
                pasted = input("Paste the address (or just press Enter once the tab says linked): ").strip()
            except EOFError:
                return
            if pasted:
                q = urllib.parse.parse_qs(urllib.parse.urlparse(pasted).query)
                got.update({k: v[0] for k, v in q.items()})
            if "error" in got:
                print("Spotify said:", got["error"]); return
        if server:
            server.server_close()
        if got.get("state") != state:
            print("That link doesn't match this sign-in attempt. Run spotify-login again."); return
        self._save(self._token_request({"grant_type": "authorization_code", "code": got["code"],
                                        "redirect_uri": self.redirect_uri}))
        print("Linked. Restart the bridge and open Music > Spotify on the PSP.")

    # ---------- API ----------
    def _api(self, method: str, path: str, query: dict | None = None, body: dict | None = None):
        url = API + path + ("?" + urllib.parse.urlencode(query) if query else "")
        data = json.dumps(body).encode() if body is not None else (b"" if method in ("PUT", "POST") else None)
        req = urllib.request.Request(url, data=data, method=method, headers={
            "Authorization": f"Bearer {self._access_token()}", "Content-Type": "application/json"})
        try:
            with urllib.request.urlopen(req, timeout=10) as r:
                raw = r.read()
                return json.loads(raw) if raw else None
        except urllib.error.HTTPError as e:
            reason = ""
            try:
                reason = json.loads(e.read()).get("error", {}).get("reason", "")
            except Exception:
                pass
            if e.code == 404 or reason == "NO_ACTIVE_DEVICE":
                raise SpotifyError(409, "Nothing is playing. Open Spotify on a device, or press □ to pick one.")
            if e.code == 403 or reason == "PREMIUM_REQUIRED":
                raise SpotifyError(403, "Controlling playback needs Spotify Premium.")
            if e.code == 401:
                self.token["expires_at"] = 0
                raise SpotifyError(503, "Spotify sign-in expired. Try again.")
            if e.code == 429:
                raise SpotifyError(429, "Spotify is busy. Try again in a moment.")
            raise SpotifyError(502, f"Spotify error {e.code}")
        except urllib.error.URLError:
            raise SpotifyError(504, "The bridge can't reach Spotify.")

    @staticmethod
    def _clean(s: str) -> str:
        return (s or "").replace("\t", " ").replace("\n", " ")

    def now(self) -> str:
        with self.lock:
            st = self._api("GET", "/me/player", {"additional_types": "episode"})
            self.last_state = st
        if not st or not st.get("item"):
            dev = (st or {}).get("device") or {}
            return f"idle\t{self._clean(dev.get('name', ''))}\n"
        item = st["item"]
        if item.get("type") == "episode":
            artist, album = item.get("show", {}).get("name", ""), item.get("show", {}).get("publisher", "")
            images = item.get("images") or item.get("show", {}).get("images", [])
        else:
            artist = ", ".join(a["name"] for a in item.get("artists", []))
            album = item.get("album", {}).get("name", "")
            images = item.get("album", {}).get("images", [])
        # pick the ~300px image: big enough for the PSP, small enough to send quickly
        img = min(images, key=lambda i: abs((i.get("width") or 300) - 300))["url"] if images else ""
        if img != self.art_url:
            self.art_url, self.art_bytes = img, b""
        dev = st.get("device") or {}
        return "\n".join([
            f"state\t{int(st.get('is_playing', False))}\t{st.get('progress_ms') or 0}\t{item.get('duration_ms') or 0}"
            f"\t{int(st.get('shuffle_state', False))}\t{dev.get('volume_percent') if dev.get('volume_percent') is not None else -1}",
            f"track\t{self._clean(item.get('name'))}\t{self._clean(artist)}\t{self._clean(album)}",
            f"device\t{self._clean(dev.get('name', ''))}\t{self._clean(dev.get('type', ''))}",
            f"art\t{item.get('id', '')}",
        ]) + "\n"

    def art(self) -> bytes:
        if not self.art_url:
            return b""
        if not self.art_bytes:
            with urllib.request.urlopen(self.art_url, timeout=10) as r:
                self.art_bytes = r.read()
        return self.art_bytes

    def command(self, cmd: str) -> str:
        st = self.last_state or {}
        vol = ((st.get("device") or {}).get("volume_percent"))
        if cmd == "play":
            self._api("PUT", "/me/player/play")
        elif cmd == "pause":
            self._api("PUT", "/me/player/pause")
        elif cmd == "toggle":
            self._api("PUT", "/me/player/pause" if st.get("is_playing") else "/me/player/play")
        elif cmd == "next":
            self._api("POST", "/me/player/next")
        elif cmd == "prev":
            self._api("POST", "/me/player/previous")
        elif cmd in ("volup", "voldown"):
            if vol is None:
                raise SpotifyError(409, "This device doesn't allow remote volume.")
            new = max(0, min(100, vol + (10 if cmd == "volup" else -10)))
            self._api("PUT", "/me/player/volume", {"volume_percent": new})
        elif cmd == "shuffle":
            self._api("PUT", "/me/player/shuffle", {"state": "false" if st.get("shuffle_state") else "true"})
        else:
            raise SpotifyError(404, "Unknown command")
        return "ok"

    def list_devices(self) -> str:
        self.devices = (self._api("GET", "/me/player/devices") or {}).get("devices", [])
        return "".join(f"dev\t{i}\t{self._clean(d['name'])}\t{self._clean(d.get('type', ''))}\t{int(d.get('is_active', False))}\n"
                       for i, d in enumerate(self.devices))

    def transfer(self, i: int) -> str:
        if not 0 <= i < len(self.devices):
            raise SpotifyError(404, "That device is gone. Refresh the list.")
        self._api("PUT", "/me/player", body={"device_ids": [self.devices[i]["id"]], "play": True})
        return "ok"

    def list_playlists(self) -> str:
        self.playlists = (self._api("GET", "/me/playlists", {"limit": 30}) or {}).get("items", [])
        self.playlists = [p for p in self.playlists if p]
        return "".join(f"pl\t{i}\t{self._clean(p['name'])}\t{(p.get('tracks') or p.get('items') or {}).get('total', 0)}\n"
                       for i, p in enumerate(self.playlists))

    def play_playlist(self, i: int) -> str:
        if not 0 <= i < len(self.playlists):
            raise SpotifyError(404, "That playlist is gone. Refresh the list.")
        self._api("PUT", "/me/player/play", body={"context_uri": self.playlists[i]["uri"]})
        return "ok"
