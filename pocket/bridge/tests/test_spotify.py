"""Tests for the Spotify remote using fake Spotify responses (no network)."""
import io, json, sys, tempfile, time, unittest, urllib.error
from pathlib import Path
from unittest import mock

sys.path.insert(0, str(Path(__file__).resolve().parents[1]))
from spotify import Spotify, SpotifyError  # noqa: E402

PLAYER = {
    "is_playing": True, "progress_ms": 61000, "shuffle_state": False,
    "device": {"name": "Living Room TV", "type": "TV", "volume_percent": 40},
    "item": {"type": "track", "id": "abc", "name": "Test Song", "duration_ms": 200000,
             "artists": [{"name": "Artist A"}, {"name": "Artist B"}],
             "album": {"name": "Test Album", "images": [
                 {"url": "https://img/640", "width": 640}, {"url": "https://img/300", "width": 300},
                 {"url": "https://img/64", "width": 64}]}},
}


class Resp(io.BytesIO):
    def __enter__(self): return self
    def __exit__(self, *a): pass


def http_error(code, reason=""):
    body = json.dumps({"error": {"status": code, "reason": reason}}).encode()
    return urllib.error.HTTPError("u", code, "x", {}, io.BytesIO(body))


class SpotifyTests(unittest.TestCase):
    def setUp(self):
        self.tmp = Path(tempfile.mkdtemp()) / "tok.json"
        self.tmp.write_text(json.dumps({"access_token": "A", "refresh_token": "R", "expires_at": time.time() + 999}))
        self.sp = Spotify({"client_id": "id", "client_secret": "sec"}, self.tmp)
        self.calls = []

    def fake(self, responses):
        def urlopen(req, timeout=0):
            self.calls.append((req.get_method(), req.full_url, req.data))
            r = responses.pop(0)
            if isinstance(r, Exception): raise r
            return Resp(json.dumps(r).encode() if r is not None else b"")
        return mock.patch("urllib.request.urlopen", urlopen)

    def test_now_playing_text(self):
        with self.fake([PLAYER]):
            out = self.sp.now()
        lines = dict(l.split("\t", 1) for l in out.strip().split("\n"))
        self.assertEqual(lines["state"], "1\t61000\t200000\t0\t40")
        self.assertEqual(lines["track"], "Test Song\tArtist A, Artist B\tTest Album")
        self.assertEqual(lines["device"], "Living Room TV\tTV")
        self.assertEqual(self.sp.art_url, "https://img/300")

    def test_idle(self):
        with self.fake([None]):
            self.assertTrue(self.sp.now().startswith("idle"))

    def test_volume_and_toggle_use_last_state(self):
        with self.fake([PLAYER, None, None]):
            self.sp.now()
            self.sp.command("volup")
            self.sp.command("toggle")
        self.assertIn("volume_percent=50", self.calls[1][1])
        self.assertTrue(self.calls[2][1].endswith("/me/player/pause"))

    def test_premium_and_no_device_errors(self):
        with self.fake([http_error(403, "PREMIUM_REQUIRED")]):
            with self.assertRaises(SpotifyError) as e: self.sp.command("next")
        self.assertIn("Premium", e.exception.message)
        with self.fake([http_error(404, "NO_ACTIVE_DEVICE")]):
            with self.assertRaises(SpotifyError) as e: self.sp.command("play")
        self.assertIn("pick one", e.exception.message)

    def test_devices_and_transfer(self):
        devs = {"devices": [{"id": "d1", "name": "Phone", "type": "Smartphone", "is_active": True},
                            {"id": "d2", "name": "TV", "type": "TV", "is_active": False}]}
        with self.fake([devs, None]):
            out = self.sp.list_devices()
            self.sp.transfer(1)
        self.assertEqual(out.splitlines()[1], "dev\t1\tTV\tTV\t0")
        self.assertEqual(json.loads(self.calls[1][2]), {"device_ids": ["d2"], "play": True})

    def test_playlists(self):
        pls = {"items": [{"name": "Gym", "uri": "spotify:playlist:1", "tracks": {"total": 12}}, None]}
        with self.fake([pls, None]):
            out = self.sp.list_playlists()
            self.sp.play_playlist(0)
        self.assertEqual(out, "pl\t0\tGym\t12\n")
        self.assertEqual(json.loads(self.calls[1][2]), {"context_uri": "spotify:playlist:1"})

    def test_token_refresh_keeps_refresh_token(self):
        self.sp.token["expires_at"] = 0
        with self.fake([{"access_token": "NEW", "expires_in": 3600}, PLAYER]):
            self.sp.now()
        self.assertEqual(self.sp.token["access_token"], "NEW")
        self.assertEqual(self.sp.token["refresh_token"], "R")
        self.assertEqual(json.loads(self.tmp.read_text())["refresh_token"], "R")


if __name__ == "__main__":
    unittest.main()
