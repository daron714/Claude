#!/usr/bin/env python3
"""Pocket bridge setup: writes config.toml here and (optionally) the PSP's config.txt.

    python3 setup.py

Asks a few questions, makes a random shared token, works out this computer's
address on your network, and puts matching settings on both sides so they
can talk to each other.
"""
import json
import secrets
import socket
import sys
import urllib.parse
import urllib.request
from pathlib import Path

if sys.version_info < (3, 11):
    sys.exit("Pocket's bridge needs Python 3.11 or newer (you have %d.%d)." % sys.version_info[:2])

HERE = Path(__file__).resolve().parent
CONFIG = HERE / "config.toml"


def ask(prompt, default=""):
    shown = f" [{default}]" if default else ""
    try:
        answer = input(f"{prompt}{shown}: ").strip()
    except EOFError:
        answer = ""
    return answer or default


def lan_ip():
    """This computer's address on the home network (no packets are sent)."""
    s = socket.socket(socket.AF_INET, socket.SOCK_DGRAM)
    try:
        s.connect(("10.255.255.255", 1))
        return s.getsockname()[0]
    except OSError:
        return "127.0.0.1"
    finally:
        s.close()


def find_city(name):
    url = "https://geocoding-api.open-meteo.com/v1/search?" + urllib.parse.urlencode({"name": name, "count": 1})
    try:
        with urllib.request.urlopen(url, timeout=10) as r:
            hits = json.load(r).get("results") or []
    except Exception as e:  # noqa: BLE001 - any failure just means "type it in"
        print(f"  (couldn't look that up: {e})")
        return None
    return hits[0] if hits else None


def toml_str(s):
    return json.dumps(s, ensure_ascii=False)     # TOML basic strings use the same escapes as JSON


def main():
    print("Pocket bridge setup\n")
    if CONFIG.exists() and ask("config.toml already exists. Replace it? (y/N)", "n").lower() != "y":
        print("Kept your existing config.toml.")
        return

    lat, lon, tz, units = 34.05, -118.24, "America/Los_Angeles", "fahrenheit"
    city = ask("Your city, for weather (e.g. Austin, Manchester)")
    if city:
        hit = find_city(city)
        if hit:
            lat, lon, tz = hit["latitude"], hit["longitude"], hit.get("timezone", tz)
            where = ", ".join(x for x in (hit.get("name"), hit.get("admin1"), hit.get("country")) if x)
            print(f"  Found {where} ({tz})")
            units = "fahrenheit" if hit.get("country_code") in ("US", "LR", "MM") else "celsius"
        else:
            print("  Not found. Using Los Angeles; edit [location] in config.toml later.")
    units = "celsius" if ask("Temperatures in F or C?", "F" if units == "fahrenheit" else "C").upper().startswith("C") else "fahrenheit"
    tv_ip = ask("Your TCL TV's IP address (Enter to skip; see README: Connect the TCL TV)")
    calendar = ask("Google Calendar secret iCal address (Enter to skip)")

    token = secrets.token_urlsafe(16)
    ip, port = lan_ip(), 8765
    lines = [
        "# Written by setup.py. Keep this file private.",
        f"token = {toml_str(token)}",
        'host = "0.0.0.0"',
        f"port = {port}",
        f"timezone = {toml_str(tz)}",
        f"units = {toml_str(units)}",
    ]
    if calendar:
        lines.append(f"calendar_ics_url = {toml_str(calendar)}")
    lines += ["# whisper_model = \"base.en\"   # for hold-to-talk; needs: pip install faster-whisper", "",
              "[location]", f"lat = {lat}", f"lon = {lon}", "",
              "[tv]", f"ip = {toml_str(tv_ip)}", "adb_port = 5555", "",
              "[spotify]   # optional, needs Premium: see README", 'client_id = ""', 'client_secret = ""',
              'redirect_uri = "http://127.0.0.1:8888/callback"', ""]
    CONFIG.write_text("\n".join(lines))
    try:
        CONFIG.chmod(0o600)
    except OSError:
        pass
    print(f"\nWrote {CONFIG}")

    psp_cfg = f"bridge={ip}\nport={port}\ntoken={token}\nprofile=1\n"
    print("\nThe PSP needs these settings in PSP/GAME/Pocket/config.txt:\n")
    print("  " + psp_cfg.replace("\n", "\n  "))
    stick = ask("Memory stick connected? Type its location to write config.txt there\n"
                "(e.g. E:\\  or  /Volumes/Untitled), or press Enter to copy it yourself")
    if stick:
        target = Path(stick).expanduser() / "PSP" / "GAME" / "Pocket"
        if not target.is_dir():
            print(f"  {target} doesn't exist. Copy the Pocket folder onto the memory stick first, then run setup again.")
        else:
            (target / "config.txt").write_text(psp_cfg)
            print(f"  Wrote {target / 'config.txt'}")
    if ip.startswith("127."):
        print("\nCouldn't find this computer's network address. Put its IP (from your router or network settings) in bridge=.")
    print("\nNext: python3 bridge.py check   (tests everything), then  python3 bridge.py")


if __name__ == "__main__":
    main()
