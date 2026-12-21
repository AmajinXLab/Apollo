#!/usr/bin/env bash
set -euo pipefail

# Configure scoped non-root permissions for /dev/uinput, /dev/uhid, and /dev/dri/renderD*.
# Uses priority 60- so TAG+="uaccess" runs before /usr/lib/udev/rules.d/73-seat-late.rules.
# Note: Adding the user to 'input' ensures access persists across lock-screen / non-active-seat
# states, but carries the trade-off of broad read access to /dev/input/event*. If you only use
# Apollo inside an unlocked active graphical seat, TAG+="uaccess" alone is sufficient.

SCRIPT_DIR="$(cd "$(dirname "${BASH_SOURCE[0]}")" && pwd)"
RULE_SRC="${SCRIPT_DIR}/60-apollo-uinput.rules"
RULE_DST="/etc/udev/rules.d/60-apollo-uinput.rules"
MODULES_DST="/etc/modules-load.d/apollo-uinput.conf"

DRY_RUN=0
TARGET_USER="${SUDO_USER:-$USER}"

while [[ $# -gt 0 ]]; do
  case "$1" in
    --dry-run)
      DRY_RUN=1
      shift
      ;;
    --user)
      if [[ $# -lt 2 ]]; then
        echo "Error: --user requires a username argument." >&2
        exit 1
      fi
      TARGET_USER="$2"
      shift 2
      ;;
    -h|--help)
      echo "Usage: $0 [--user <username>] [--dry-run]"
      exit 0
      ;;
    *)
      echo "Error: unknown option '$1'." >&2
      echo "Usage: $0 [--user <username>] [--dry-run]" >&2
      exit 1
      ;;
  esac
done

if [[ ! -f "$RULE_SRC" ]]; then
  echo "Error: rule file not found at $RULE_SRC" >&2
  exit 1
fi

if ! id "$TARGET_USER" >/dev/null 2>&1; then
  echo "Error: user '$TARGET_USER' does not exist." >&2
  exit 1
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
  echo "[dry-run] Target user: $TARGET_USER"
  echo "[dry-run] Would install $RULE_SRC -> $RULE_DST (mode 0644)"
  echo "[dry-run] Would write 'uinput' -> $MODULES_DST"
  echo "[dry-run] Would run: sudo modprobe uinput || true"
  echo "[dry-run] Would run: sudo usermod -aG input,render $TARGET_USER"
  echo "[dry-run] Would run: sudo udevadm control --reload-rules"
  echo "[dry-run] Would run: sudo udevadm trigger --property-match=DEVNAME=/dev/uinput"
  echo "[dry-run] Would run: sudo udevadm trigger --property-match=DEVNAME=/dev/uhid || true"
  exit 0
fi

echo "Installing udev rule to $RULE_DST..."
sudo install -m 0644 "$RULE_SRC" "$RULE_DST"

echo "Configuring uinput autoload at $MODULES_DST..."
printf 'uinput\n' | sudo tee "$MODULES_DST" >/dev/null

echo "Loading uinput kernel module..."
sudo modprobe uinput || true

echo "Adding '$TARGET_USER' to 'input' and 'render' groups..."
sudo usermod -aG input,render "$TARGET_USER"

echo "Reloading and triggering udev rules..."
sudo udevadm control --reload-rules
sudo udevadm trigger --property-match=DEVNAME=/dev/uinput
sudo udevadm trigger --property-match=DEVNAME=/dev/uhid || true
sudo udevadm settle || true

echo "=== DEVICE PERMISSIONS ==="
ls -la /dev/uinput /dev/dri/renderD* 2>/dev/null || true
if command -v getfacl >/dev/null 2>&1; then
  getfacl -p /dev/uinput /dev/dri/renderD* 2>/dev/null || true
fi

echo "=== USER GROUPS ==="
id "$TARGET_USER"
echo "Note: Newly added group memberships ('input', 'render') take effect in new login sessions/reboots."
echo "      TAG+=\"uaccess\" grants immediate access inside the active graphical seat session."
echo "      Security note: 'input' group enables access during lock-screen/inactive seat states but grants broad /dev/input/event* access."
