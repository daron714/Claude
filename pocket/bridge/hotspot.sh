#!/usr/bin/env bash
# Turn the bridge computer (a Raspberry Pi or any Linux box with NetworkManager)
# into a small 2.4 GHz WPA2 access point just for the PSP.
#
# Why: the PSP-3000 radio is 802.11b, 2.4 GHz, and its newest security is
# WPA2-PSK (AES). Routers set to WPA3-only, 5/6 GHz-only, or "WiFi 6/7
# optimised" (no legacy rates) are invisible or unjoinable to it. Rather than
# weakening your main network, the bridge hosts its own network that the PSP
# can join, while the bridge itself stays on your normal network by Ethernet.
#
# Usage:  sudo ./hotspot.sh up   [SSID] [PASSWORD]
#         sudo ./hotspot.sh down
#         ./hotspot.sh status
#
# Needs: NetworkManager (nmcli), a WiFi adapter that supports AP mode
#        (the Pi 3/4/5 built-in radio does), and Ethernet for the uplink.
set -euo pipefail

CON=PocketNet
IFACE=${POCKET_WIFI_IFACE:-wlan0}

case "${1:-}" in
  up)
    SSID=${2:-PocketNet}
    PASS=${3:-}
    if [ ${#PASS} -lt 8 ] || [ ${#PASS} -gt 63 ]; then
      echo "Give a password of 8-63 characters: sudo $0 up $SSID <password>" >&2
      exit 1
    fi
    command -v nmcli >/dev/null || { echo "nmcli not found (install NetworkManager)" >&2; exit 1; }
    nmcli con delete "$CON" >/dev/null 2>&1 || true
    # band bg = 2.4 GHz with 802.11b rates allowed; rsn + ccmp = WPA2-AES only,
    # which is the newest mode the PSP speaks. ipv4.method shared runs DHCP and
    # NAT, so the PSP gets an address and the bridge is at 10.42.0.1.
    nmcli con add type wifi ifname "$IFACE" con-name "$CON" autoconnect yes ssid "$SSID" \
      802-11-wireless.mode ap 802-11-wireless.band bg 802-11-wireless.channel 6 \
      wifi-sec.key-mgmt wpa-psk wifi-sec.proto rsn wifi-sec.pairwise ccmp wifi-sec.group ccmp \
      wifi-sec.pmf disable wifi-sec.psk "$PASS" \
      ipv4.method shared ipv4.addresses 10.42.0.1/24 ipv6.method disabled
    nmcli con up "$CON"
    echo
    echo "PSP network is up."
    echo "  On the PSP: Settings > Network Settings > Infrastructure Mode > New Connection"
    echo "    SSID: $SSID   Security: WPA2-PSK (AES)   Address: Easy"
    echo "  In ms0:/PSP/GAME/Pocket/config.txt set:  bridge=10.42.0.1"
    echo "  In bridge/config.toml set:  host = \"0.0.0.0\"  (or \"10.42.0.1\")"
    ;;
  down)
    nmcli con down "$CON" || true
    nmcli con delete "$CON" || true
    ;;
  status)
    nmcli -f GENERAL.STATE,IP4.ADDRESS con show "$CON" 2>/dev/null || echo "$CON is not set up"
    ;;
  *)
    sed -n '2,16p' "$0"
    exit 1
    ;;
esac
