#!/usr/bin/env bash
# Start the Pocket bridge automatically at boot (Raspberry Pi / Linux with systemd).
#   sudo ./install-service.sh          install and start
#   sudo ./install-service.sh remove   stop and remove
# Claude credentials: an `ant auth login` profile of the user who runs this,
# or ANTHROPIC_API_KEY=... in bridge.env next to bridge.py (keep it private).
set -euo pipefail
[ "$(id -u)" = 0 ] || { echo "Run with sudo: sudo $0" >&2; exit 1; }
UNIT=/etc/systemd/system/pocket-bridge.service
if [ "${1:-}" = remove ]; then
  systemctl disable --now pocket-bridge 2>/dev/null || true
  rm -f "$UNIT"; systemctl daemon-reload; echo "Removed."; exit 0
fi
DIR=$(cd "$(dirname "$0")" && pwd)
RUN_AS=${SUDO_USER:-root}
PY="$DIR/.venv/bin/python3"
[ -x "$PY" ] || { echo "No virtual environment at $DIR/.venv. Do INSTALL.md Part 1 step 3 first." >&2; exit 1; }
[ -f "$DIR/config.toml" ] || { echo "No config.toml yet. Run: python3 setup.py" >&2; exit 1; }
[ -f "$DIR/bridge.env" ] && chmod 600 "$DIR/bridge.env"
cat > "$UNIT" <<UNITEOF
[Unit]
Description=Pocket bridge for the PSP
After=network-online.target
Wants=network-online.target

[Service]
User=$RUN_AS
WorkingDirectory=$DIR
ExecStart=$PY $DIR/bridge.py
EnvironmentFile=-$DIR/bridge.env
Restart=on-failure
RestartSec=5

[Install]
WantedBy=multi-user.target
UNITEOF
systemctl daemon-reload
systemctl enable --now pocket-bridge
sleep 2
systemctl --no-pager --lines=5 status pocket-bridge || true
echo
echo "Installed. Logs: journalctl -u pocket-bridge -f"
