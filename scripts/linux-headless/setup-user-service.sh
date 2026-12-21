#!/usr/bin/env bash
set -euo pipefail

# Install the systemd --user unit for AmajinXLab/Apollo Linux headless.
# The unit is named apollo-headless.service so it can coexist with an
# existing Sunshine installation and its sunshine.service unit.
#
# Run this as the desktop user (not root) from inside an active GNOME
# Wayland session after building and installing Apollo assets.

SERVICE_NAME="apollo-headless.service"
DEFAULT_PREFIX="/usr/local"

PREFIX="$DEFAULT_PREFIX"
BINARY=""
ASSETS_DIR=""
DRY_RUN=0
START_NOW=0
UNINSTALL=0
NO_LINGER=0

usage() {
  cat <<EOF
Usage: $0 [options]

Install and enable the systemd --user unit '${SERVICE_NAME}' for Apollo.

Options:
  --prefix <dir>       Install prefix containing bin/sunshine and assets/
                       (default: ${DEFAULT_PREFIX})
  --binary <path>      Override the Apollo executable path
                       (default: <prefix>/bin/sunshine)
  --assets-dir <dir>   Override the Apollo assets directory
                       (default: <prefix>/assets)
  --start              Restart ${SERVICE_NAME} after installing/enabling it
  --no-linger          Do not automatically call 'loginctl enable-linger'
  --uninstall          Stop, disable, and remove ${SERVICE_NAME}
  --dry-run            Show what would be done without changing files/units
  -h, --help           Show this help

Examples:
  $0 --dry-run
  $0
  $0 --prefix /opt/apollo-headless --start
EOF
}

require_value() {
  if [[ $# -lt 2 || -z "$2" ]]; then
    echo "Error: $1 requires a value." >&2
    exit 1
  fi
}

while [[ $# -gt 0 ]]; do
  case "$1" in
    --prefix)
      require_value "$@"
      PREFIX="$2"
      shift 2
      ;;
    --binary)
      require_value "$@"
      BINARY="$2"
      shift 2
      ;;
    --assets-dir)
      require_value "$@"
      ASSETS_DIR="$2"
      shift 2
      ;;
    --start)
      START_NOW=1
      shift
      ;;
    --no-linger)
      NO_LINGER=1
      shift
      ;;
    --uninstall)
      UNINSTALL=1
      shift
      ;;
    --dry-run)
      DRY_RUN=1
      shift
      ;;
    -h|--help)
      usage
      exit 0
      ;;
    *)
      echo "Error: unknown option '$1'." >&2
      usage >&2
      exit 1
      ;;
  esac
done

if [[ -z "$BINARY" ]]; then
  BINARY="${PREFIX}/bin/sunshine"
fi
if [[ -z "$ASSETS_DIR" ]]; then
  ASSETS_DIR="${PREFIX}/assets"
fi

if [[ "$(id -u)" -eq 0 && "$DRY_RUN" -eq 0 ]]; then
  echo "Error: run this script as the target desktop user, not root/sudo." >&2
  echo "       (systemd --user units belong to the user's own manager.)" >&2
  exit 1
fi

UNIT_DIR="${XDG_CONFIG_HOME:-$HOME/.config}/systemd/user"
UNIT_PATH="${UNIT_DIR}/${SERVICE_NAME}"

if [[ "$UNINSTALL" -eq 1 ]]; then
  if [[ "$DRY_RUN" -eq 1 ]]; then
    echo "[dry-run] Would stop/disable ${SERVICE_NAME} if loaded."
    echo "[dry-run] Would remove ${UNIT_PATH}"
    echo "[dry-run] Would run: systemctl --user daemon-reload"
    exit 0
  fi

  systemctl --user disable --now "$SERVICE_NAME" >/dev/null 2>&1 || true
  systemctl --user stop "$SERVICE_NAME" >/dev/null 2>&1 || true
  rm -f "$UNIT_PATH"
  systemctl --user daemon-reload
  echo "Removed ${SERVICE_NAME} (${UNIT_PATH})."
  exit 0
fi

if [[ "$DRY_RUN" -eq 0 ]] && ! systemctl --user show-environment >/dev/null 2>&1; then
  echo "Error: systemd --user is not reachable in this environment." >&2
  echo "       Run inside the user's GNOME session (check XDG_RUNTIME_DIR/DBUS_SESSION_BUS_ADDRESS)." >&2
  exit 1
fi

TARGET_USER="$(id -un)"

if [[ "$DRY_RUN" -eq 0 ]]; then
  if [[ ! -x "$BINARY" ]]; then
    echo "Error: Apollo executable not found/executable at '${BINARY}'." >&2
    echo "       Build and install Apollo first, e.g.:" >&2
    echo "         cmake --build build -j\$(nproc)" >&2
    echo "         sudo cmake --install build" >&2
    echo "       Or pass --prefix/--binary to match your install." >&2
    exit 1
  fi
  if [[ ! -f "${ASSETS_DIR}/web/index.html" || ! -d "${ASSETS_DIR}/shaders/opengl" ]]; then
    echo "Error: Apollo assets are missing or incomplete in '${ASSETS_DIR}'." >&2
    echo "       Expected ${ASSETS_DIR}/web/index.html and ${ASSETS_DIR}/shaders/opengl/." >&2
    echo "       Install them with: sudo cmake --install build" >&2
    echo "       (SUNSHINE_ASSETS_DIR is compiled into the binary at CMake configure time.)" >&2
    exit 1
  fi
fi

if command -v systemctl >/dev/null 2>&1; then
  sunshine_units="$(systemctl --user list-unit-files sunshine.service --no-legend 2>/dev/null || true)"
  if [[ "$sunshine_units" == sunshine.service* ]]; then
    echo "Warning: an existing user unit 'sunshine.service' was detected." >&2
    echo "         ${SERVICE_NAME} is installed separately and does not modify it;" >&2
    echo "         do not run both against the same Apollo/Sunshine ports." >&2
  fi
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
  echo "[dry-run] Unit path: ${UNIT_PATH}"
  echo "[dry-run] ExecStart: ${BINARY}"
  echo "[dry-run] Assets dir: ${ASSETS_DIR}"
  if [[ ! -x "$BINARY" ]]; then
    echo "[dry-run] Note: ${BINARY} is not installed yet (run 'sudo cmake --install build')."
  fi
  if [[ ! -f "${ASSETS_DIR}/web/index.html" ]]; then
    echo "[dry-run] Note: ${ASSETS_DIR}/web/index.html is missing (run 'sudo cmake --install build')."
  fi
  echo "[dry-run] Would write [Unit] ${SERVICE_NAME}:"
  echo "[dry-run]   WantedBy=gnome-session.target, PartOf=gnome-session.target"
  echo "[dry-run]   After=gnome-session.target graphical-session.target pipewire.service pipewire-pulse.service"
  echo "[dry-run]   ExecStartPre uses busctl --user status (up to 30s) for org.gnome.Mutter.ScreenCast"
  echo "[dry-run]   NoNewPrivileges=yes, quoted ExecStart=\"${BINARY}\""
  echo "[dry-run] Would run: systemctl --user daemon-reload"
  echo "[dry-run] Would run: systemctl --user enable ${SERVICE_NAME}"
  if [[ "$START_NOW" -eq 1 ]]; then
    echo "[dry-run] Would run: systemctl --user restart ${SERVICE_NAME}"
  fi
  if [[ "$NO_LINGER" -eq 1 ]]; then
    echo "[dry-run] Linger auto-enable disabled (--no-linger)."
  fi
  echo "[dry-run] Would verify: loginctl Linger, /dev/uinput, /dev/dri/renderD*, Mutter ScreenCast D-Bus, PipeWire user services"
  exit 0
fi

mkdir -p "$UNIT_DIR"
cat > "$UNIT_PATH" <<EOF
[Unit]
Description=Apollo Linux Headless (AmajinXLab fork)
Documentation=https://github.com/AmajinXLab/Apollo
StartLimitIntervalSec=500
StartLimitBurst=5
After=gnome-session.target graphical-session.target pipewire.service pipewire-pulse.service
Wants=pipewire.service pipewire-pulse.service
PartOf=gnome-session.target

[Service]
Type=simple
NoNewPrivileges=yes
# Wait briefly for GNOME Shell to own the Mutter ScreenCast D-Bus service.
ExecStartPre=/usr/bin/timeout 30s /bin/sh -c 'until /usr/bin/busctl --user status org.gnome.Mutter.ScreenCast >/dev/null 2>&1; do sleep 1; done'
ExecStart="${BINARY}"
Restart=on-failure
RestartSec=5s

[Install]
WantedBy=gnome-session.target
EOF
chmod 0644 "$UNIT_PATH"

echo "Installed ${UNIT_PATH}"
systemctl --user daemon-reload
systemctl --user enable "$SERVICE_NAME"

FAILURES=0
pass() {
  echo "  [PASS] $1"
}
fail() {
  echo "  [FAIL] $1"
  FAILURES=$((FAILURES + 1))
}

echo "=== PREREQUISITE CHECKS ==="

linger="$(loginctl show-user "$TARGET_USER" -p Linger --value 2>/dev/null || true)"
if [[ "$linger" == "yes" ]]; then
  pass "Linger enabled for user '${TARGET_USER}'"
elif [[ "$NO_LINGER" -eq 1 ]]; then
  echo "  [WARN] Linger is '${linger:-unknown}' for '${TARGET_USER}' (--no-linger specified; skipping auto-enable)."
else
  if loginctl enable-linger "$TARGET_USER" >/dev/null 2>&1; then
    pass "Enabled Linger for user '${TARGET_USER}'"
  else
    fail "Linger is '${linger:-unknown}' for '${TARGET_USER}' (run: sudo loginctl enable-linger ${TARGET_USER})"
  fi
fi

if [[ -r /dev/uinput && -w /dev/uinput ]]; then
  pass "/dev/uinput is readable/writable"
else
  fail "/dev/uinput is not readable/writable (run scripts/linux-headless/setup-device-permissions.sh, then re-login)"
fi

readable_render_nodes=()
for node in /dev/dri/renderD*; do
  if [[ -e "$node" && -r "$node" && -w "$node" ]]; then
    readable_render_nodes+=("$node")
  fi
done
if [[ "${#readable_render_nodes[@]}" -gt 0 ]]; then
  pass "DRM render node(s) readable/writable: ${readable_render_nodes[*]}"
else
  fail "No readable/writable /dev/dri/renderD* device found (run scripts/linux-headless/setup-device-permissions.sh, then re-login)"
fi

if busctl --user status org.gnome.Mutter.ScreenCast >/dev/null 2>&1; then
  pass "Mutter ScreenCast D-Bus service is available"
else
  fail "org.gnome.Mutter.ScreenCast not found on the user bus (run inside an active GNOME Wayland session)"
fi

if systemctl --user is-active --quiet pipewire.service && systemctl --user is-active --quiet pipewire-pulse.service; then
  pass "PipeWire user services are active"
else
  fail "PipeWire user services are not both active (pipewire.service / pipewire-pulse.service)"
fi

if systemctl --user is-enabled --quiet "$SERVICE_NAME"; then
  pass "${SERVICE_NAME} is enabled for gnome-session.target"
else
  fail "${SERVICE_NAME} is not enabled"
fi

echo "=== SUMMARY ==="
if [[ "$FAILURES" -gt 0 ]]; then
  echo "${SERVICE_NAME} installed and enabled, but ${FAILURES} prerequisite check(s) failed."
  exit 1
fi

echo "${SERVICE_NAME} installed and enabled for user '${TARGET_USER}'."
if [[ "$START_NOW" -eq 1 ]]; then
  systemctl --user restart "$SERVICE_NAME"
  sleep 1
  systemctl --user --no-pager --full status "$SERVICE_NAME" | sed -n '1,12p' || true
else
  echo "Start it now with: systemctl --user start ${SERVICE_NAME}"
  echo "Or re-run with --start to restart immediately after installation."
fi
