#!/usr/bin/env bash
set -euo pipefail

# Minimal Ubuntu 26.04 MVP dependencies for AmajinXLab/Apollo (GNOME Wayland + H.264 VAAPI).
# Supports --dry-run to preview apt actions without modifying the system.

DRY_RUN=0
if [[ "${1:-}" == "--dry-run" ]]; then
  DRY_RUN=1
  shift
fi

if [[ $# -gt 0 ]]; then
  echo "Usage: $0 [--dry-run]" >&2
  exit 1
fi

PACKAGES=(
  # Build tools
  build-essential
  cmake
  ninja-build
  pkg-config
  git
  # Apollo Linux baseline
  libcap-dev
  libcurl4-openssl-dev
  libdrm-dev
  libevdev-dev
  libgbm-dev
  libminiupnpc-dev
  libnotify-dev
  libnuma-dev
  libopus-dev
  libpulse-dev
  libssl-dev
  libva-dev
  libwayland-dev
  libwayland-bin
  libx11-dev
  libxcb-shm0-dev
  libxcb-xfixes0-dev
  libxcb1-dev
  libxfixes-dev
  libxrandr-dev
  libxtst-dev
  libayatana-appindicator3-dev
  nlohmann-json3-dev
  udev
  # M3 Mutter ScreenCast + PipeWire backend (sd-bus chosen over gio-2.0)
  libpipewire-0.3-dev
  libsystemd-dev
)

# Install non-free Intel VAAPI driver on Intel GPUs (vendor 0x8086) so H.264/HEVC
# EncSlice supports VBR/CBR bitrate control instead of CQP-only low-power mode.
if grep -qis '^0x8086$' /sys/class/drm/renderD*/device/vendor 2>/dev/null; then
  if apt-cache show intel-media-va-driver-non-free >/dev/null 2>&1; then
    echo "Detected Intel GPU (0x8086): adding intel-media-va-driver-non-free"
    PACKAGES+=(intel-media-va-driver-non-free)
  else
    echo "WARNING: Detected Intel GPU (0x8086), but 'intel-media-va-driver-non-free' is not available in current apt repos." >&2
    echo "         Enable 'universe'/'multiverse' (or run 'sudo apt-get update') so H.264/HEVC VAAPI VBR works properly." >&2
  fi
fi

if ! command -v npm >/dev/null 2>&1; then
  echo "WARNING: 'npm' not found in PATH." >&2
  echo "         Apollo's Web UI target requires Node.js/npm (e.g., via nvm or 'sudo apt-get install npm')." >&2
fi

if [[ "$DRY_RUN" -eq 1 ]]; then
  echo "[dry-run] Skipping apt-get update."
  echo "[dry-run] Running: sudo apt-get install -s -y ${PACKAGES[*]}"
  sudo apt-get install -s -y "${PACKAGES[@]}"
  exit 0
fi

echo "Updating package index..."
sudo apt-get update

echo "Installing minimal Apollo Linux headless dependencies..."
sudo apt-get install -y "${PACKAGES[@]}"

echo "Done."
