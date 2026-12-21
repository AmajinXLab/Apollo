# Linux Headless Setup Guide — AmajinXLab/Apollo

Target: **Ubuntu 26.04 LTS (GNOME Wayland)** with **Mutter ScreenCast + PipeWire**
virtual/physical displays (**DMA-BUF zero-copy** with automatic SHM fallback) and
**Intel VAAPI H.264 / HEVC VBR** encoding. This guide walks through a clean
install on another PC.

> Fork scope: `master` in `AmajinXLab/Apollo` (upstream `ClassicOldSong/Apollo` tracked via `upstream` remote). Upstream `docs/` is
> intentionally left untouched; all Linux-headless documentation lives in
> `docs/linux-headless/`.

## 1. How the Pieces Fit

- **Display:** GNOME Shell / Mutter `RecordMonitor` captures the primary
  physical monitor for **Desktop** mode, and `RecordVirtual` creates `Meta-*`
  virtual outputs for **Virtual Display** mode (or automatically when no
  physical monitor is attached).
- **Capture:** PipeWire negotiates **DMA-BUF zero-copy** (`SPA_DATA_DmaBuf` →
  `va_vram_t`, prioritizing `Y_TILED` / `X_TILED` / `LINEAR`) by default on
  VAAPI, with automatic runtime fallback to **SHM** (`SPA_DATA_MemFd` /
  `MemPtr`) if DMA-BUF negotiation or EGL import fails (`ADR-008` extended).
- **Encode:** VAAPI (`h264_vaapi` and `hevc_vaapi`, VBR with speed-optimized
  quality level from `VAConfigAttribEncQualityRange`) on `/dev/dri/renderD*`
  (`intel-media-va-driver-non-free` auto-detected on Intel GPUs when available
  in apt repos).
- **Input:** `inputtino` uses `/dev/uinput` as the non-root desktop user; mouse,
  touch, and pen coordinates are aligned across physical/logical HiDPI scaling
  and multi-monitor offsets.
- **Audio:** PipeWire/PulseAudio `.monitor` capture from the default sink, or
  from Apollo's automatic `sink-sunshine-*` virtual null sinks when no host sink
  is available.
- **Service:** `apollo-headless.service` is a **systemd --user** unit bound to
  `gnome-session.target`. It does **not** replace `sunshine.service`.

## 2. Prerequisites

- Ubuntu 26.04 LTS with GNOME Wayland and PipeWire.
- Intel VAAPI-capable GPU (validated on Intel UHD 630 / `i915`).
- An active GNOME user session. For unattended headless boot, enable GDM
  automatic login (the target PC uses `AutomaticLoginEnable = true`); keep
  `gnome-remote-desktop` (RDP port `3389`) available as rescue access if
  desired.
- Node.js/npm on `PATH` for the Web UI build target (for example via nvm;
  `install-deps-ubuntu.sh` warns if `npm` is missing).

## 3. Build and Install Assets

```bash
git clone https://github.com/AmajinXLab/Apollo.git
cd Apollo
git submodule update --init --recursive

./scripts/linux-headless/install-deps-ubuntu.sh

cmake -S . -B build -G Ninja \
  -DCMAKE_BUILD_TYPE=Release \
  -DSUNSHINE_ENABLE_CUDA=OFF \
  -DCMAKE_POLICY_VERSION_MINIMUM=3.5

cmake --build build -j"$(nproc)"

sudo cmake --install build
```

`cmake --install` installs the binary (`/usr/local/bin/sunshine`), the Web UI,
shaders, and application icons. `SUNSHINE_ASSETS_DIR` (`/usr/local/assets`) is
compiled into the binary, so running straight from `build/` is only suitable
for development; the service requires the installed assets.

Verify the install:

```bash
ls -l /usr/local/bin/sunshine \
      /usr/local/assets/web/index.html \
      /usr/local/assets/shaders/opengl
```

If you need to coexist with an existing Sunshine package install, use a
distinct configure-time prefix instead, for example
`-DCMAKE_INSTALL_PREFIX=/opt/apollo-headless` (the assets path is derived from
the same prefix). Then install with `sudo cmake --install build` and pass
`--prefix /opt/apollo-headless` to `setup-user-service.sh`.

## 4. Device Permissions (Non-Root)

```bash
./scripts/linux-headless/setup-device-permissions.sh
```

This installs `60-apollo-uinput.rules`, autoloads `uinput`, and adds the user to
the `input` and `render` groups. The `TAG+="uaccess"` rule grants access in the
active seat immediately; group membership takes effect on a new login/reboot.

Verify as the desktop user (after re-login if needed):

```bash
test -r /dev/uinput && test -w /dev/uinput && echo "uinput OK"
ls -l /dev/dri/renderD* && echo "check rw access above"
```

> `/dev/uhid` is only needed for virtual gamepads; if a `Gamepad ds5 ...
> Permission denied` warning appears before a fresh login, it does not affect
> mouse/keyboard/audio streaming.

## 5. Install the systemd --user Service

Run as the desktop user (not with `sudo`) from inside the active GNOME session:

```bash
./scripts/linux-headless/setup-user-service.sh --dry-run
./scripts/linux-headless/setup-user-service.sh
systemctl --user start apollo-headless.service
```

Useful options:

- `--prefix <dir>` — install prefix (default `/usr/local`).
- `--binary <path>` / `--assets-dir <dir>` — override paths explicitly.
- `--start` — restart the service after installing/enabling (applies updates).
- `--no-linger` — skip automatic `loginctl enable-linger` (warn instead).
- `--uninstall` — stop, disable, and remove `apollo-headless.service`.
- `--dry-run` — preview without changing files or systemd state.

The script writes `~/.config/systemd/user/apollo-headless.service`, enables it,
and verifies:

- `loginctl` `Linger=yes` for the user (auto-enables unless `--no-linger` is passed),
- non-root read/write access to `/dev/uinput` and at least one `/dev/dri/renderD*` node,
- `org.gnome.Mutter.ScreenCast` on the user session bus,
- active `pipewire.service` and `pipewire-pulse.service`,
- the unit is enabled.

The generated unit:

- is **wanted by and part of** `gnome-session.target`,
- starts after `gnome-session.target`, `graphical-session.target`, and
  PipeWire user services,
- sets `NoNewPrivileges=yes`,
- waits up to 30 seconds for `org.gnome.Mutter.ScreenCast` via `busctl --user status`
  before launching Apollo,
- runs the quoted `ExecStart` binary path as the desktop user with `Restart=on-failure`.

Check service state:

```bash
systemctl --user status apollo-headless.service --no-pager
systemctl --user is-enabled apollo-headless.service
journalctl --user -u apollo-headless.service -n 50 --no-pager
```

## 6. Configure Apollo

Open the Web UI (first visit asks you to create the admin username/password):

```text
https://<host-ip>:47990
```

In the Web UI you can pair Moonlight/Artemis, manage applications, and change
Audio/Video settings. Recommended settings in
`~/.config/sunshine/sunshine.conf` (or the Web UI) are:

```ini
headless_mode = disabled
capture = pipewire
system_tray = disabled
min_log_level = info
```

- `headless_mode = disabled` keeps **Desktop** capturing the primary physical
  monitor (`RecordMonitor`) while **Virtual Display** creates a separate
  `Meta-*` monitor (`RecordVirtual`) and falls back automatically to virtual
  when no physical monitor is connected. Set `headless_mode = enabled` only if
  you want **Desktop** to force a virtual screen even while a monitor is plugged in.
- `capture = pipewire` is the fork's Mutter/PipeWire backend (auto-detected on
  GNOME Wayland when omitted).
- `audio_sink` may be left empty: Apollo uses the default sink `.monitor` when
  a host sink exists, and automatically falls back to temporary virtual null
  sinks (`sink-sunshine-stereo`, `-surround51`, `-surround71`) when no host sink
  is present. Virtual sinks are unloaded after the stream stops.
- Input works through `/dev/uinput`; no `CAP_SYS_ADMIN` is required.

## 7. Start Streaming

1. Open `https://<host-ip>:47990` and create the admin account.
2. Pair Moonlight/Artemis from the Web UI or with a PIN.
3. Start **Virtual Display** (virtual `Meta-*` monitor) or **Desktop** (physical
   primary monitor, or automatic virtual fallback when unplugged).
4. Confirm video, mouse/keyboard/scroll, and audio playback from the client.
5. Stop the stream and confirm no `Meta-*` virtual monitor remains:

```bash
busctl --user call org.gnome.Mutter.DisplayConfig \
  /org/gnome/Mutter/DisplayConfig \
  org.gnome.Mutter.DisplayConfig GetCurrentState | grep -o '"Meta-[0-9]*"' || true
```

## 8. Startup Model: Pre-Login vs Post-Login

- `Linger=yes` keeps the **systemd --user manager** alive after boot, but by
  itself it does **not** provide a GNOME session, Mutter ScreenCast D-Bus, or
  PipeWire session services.
- Because the unit is bound to `gnome-session.target`, it starts automatically
  **after GNOME logs in**. On the target PC GDM automatic login is enabled, so
  the session and Apollo start after boot.
- At the GDM login screen (before any user GNOME session exists, or with
  auto-login disabled), Apollo is intentionally not started and `RecordVirtual`
  is unavailable. Use local login, automatic login, or rescue access such as
  `gnome-remote-desktop` on port `3389` to start a desktop session first.
- Lock-screen behavior and physical-monitor-unplugged operation have been
  verified (`T-011` / `QA-REPORT.md` — `DONE`).

## 9. Coexistence with Sunshine and `gnome-remote-desktop`

- The unit is named `apollo-headless.service` and is installed only under
  `~/.config/systemd/user/`; it never writes or modifies `sunshine.service`.
- `gnome-remote-desktop.service` remains active on port `3389`; Apollo uses
  GameStream ports `47984`, `47989`, `47990`, and `48010`.
- Do not run Apollo and upstream Sunshine simultaneously against the same
  ports/config. If you already have Sunshine installed in `/usr/bin` or
  `/usr/local`, install Apollo with a separate prefix as shown above.
- Per `ADR-006`, package metadata/`PROJECT_FQDN` remains
  `dev.lizardbyte.app.Sunshine` for the MVP; only the user service is
  fork-specific.

## 10. Verification and Troubleshooting

```bash
# Service and listening ports
systemctl --user status apollo-headless.service --no-pager
ss -ltnp | grep -E ':(47984|47989|47990|48010|3389)\b'

# Web UI (GET; root returns 307 to /welcome)
curl -ksS -o /dev/null -w '%{http_code}\n' https://127.0.0.1:47990/

# Apollo log
tail -n 80 ~/.config/sunshine/sunshine.log
```

- **`Unable to initialize capture method` / Mutter D-Bus missing:** Run inside
  an active GNOME Wayland session; check `busctl --user status
  org.gnome.Mutter.ScreenCast`.
- **`/dev/uinput` permission denied / `pen_touch` disabled:** Run
  `setup-device-permissions.sh`, then log out/in or reboot.
- **Assets or Web UI missing:** Run `sudo cmake --install build`; confirm
  `/usr/local/assets/web/index.html` and `/usr/local/assets/shaders/opengl/`
  exist (or match `--prefix`).
- **No `h264_vaapi` / `hevc_vaapi` VBR encoder:** Check `ls -l /dev/dri/renderD*`,
  `getfacl`, and confirm `intel-media-va-driver-non-free` is installed on Intel
  GPUs (`universe`/`multiverse` enabled); the log should report
  `Using normal encoding mode`, `Using VAAPI speed-optimized quality level`,
  `Found H.264 encoder: h264_vaapi [vaapi]`, and `Found HEVC encoder: hevc_vaapi [vaapi]`.
- **No audio:** Check `pactl info` and `pactl list short sinks`; Apollo logs the
  selected sink and creates `sink-sunshine-*` null sinks automatically when
  needed.
- **Unit did not start at boot:** Confirm GDM automatic login or log into GNOME;
  check `systemctl --user is-enabled apollo-headless.service` and
  `loginctl show-user "$USER" -p Linger`.

Related documents: `ARCHITECTURE.md`, `QA-REPORT.md`, `TASKS.md`,
`DECISION-LOG.md`, `REVISIONS.md`.
