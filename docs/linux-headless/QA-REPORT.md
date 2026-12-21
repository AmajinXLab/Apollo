# QA Report — T-015 Deployment, Service & Clean-Check Walkthrough

- **Date:** 2026-12-21 (WIB)
- **Branch:** `feat/linux-headless`
- **Base commit during build:** `056cb6df` (T-014a/T-014b); latest verified commit: `688e9cc0` (`REV-004`–`REV-008`)
- **Host:** Ubuntu 26.04.1 LTS, kernel `7.0.0-48-generic`, Intel Core i3-8100T,
  Intel UHD 630 (`/dev/dri/renderD128`), 7.5 GiB RAM
- **Session stack:** GNOME Shell 50.1 (Mutter 18), PipeWire 1.6.2,
  `gnome-remote-desktop 50.2` on port `3389`, GDM automatic login enabled
  (`AutomaticLoginEnable = true`, `AutomaticLogin = jalaludinamd`)
- **User:** `jalaludinamd` (uid 1000, non-root), `Linger=yes`

## 1. Deliverables Verified

- `scripts/linux-headless/setup-user-service.sh` — installs, enables, verifies,
  restarts, and uninstalls `apollo-headless.service` (`systemd --user`); does not
  modify `sunshine.service`.
- `docs/linux-headless/HEADLESS-GUIDE.md` — clean-PC build/install/permissions/
  service/configuration/startup/coexistence/troubleshooting guide.
- Permanent assets installed via `sudo cmake --install build`
  (`/usr/local/bin/sunshine`, `/usr/local/assets`, icons, desktop entries).
- This QA report.

## 2. Automated Evidence

### 2.1 Build & Install

- Re-configure (`cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
  -DSUNSHINE_ENABLE_CUDA=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5`) completed
  (`0.6s`); build (`cmake --build build -j3`, 57 targets including Web UI)
  exited `0`; `./build/sunshine --help` exited `0`.
- `sudo cmake --install build` exited `0`; installed:
  - `/usr/local/bin/sunshine -> /usr/local/bin/sunshine-0.0.0.056cb6df`
  - `/usr/local/assets/` (`3.3M`, includes `web/index.html` and
    `shaders/opengl/{ConvertUV.vert,ConvertUV.frag,ConvertY.frag,Scene.vert,Scene.frag}`)
  - icons, `.desktop`, and metainfo files.
- Installer does not install/overwrite a `sunshine.service` unit.

### 2.2 `setup-user-service.sh` Behaviour

- `--help` exit `0`; `--dry-run` exit `0` (before and after assets install);
  `--uninstall --dry-run` exit `0`.
- Missing binary (`--binary /tmp/opencode/does-not-exist`) exits `1` with
  `sudo cmake --install build` guidance; missing assets exits `1` with
  `SUNSHINE_ASSETS_DIR` / install guidance.
- Actual install exit `0`, all prerequisite checks `PASS`:
  - `Linger enabled for user 'jalaludinamd'`
  - `/dev/uinput is readable/writable`
  - `/dev/dri/renderD128 is readable/writable`
  - `Mutter ScreenCast D-Bus service is available`
  - `PipeWire user services are active`
  - `apollo-headless.service is enabled for gnome-session.target`
- Enabled symlink created:
  `~/.config/systemd/user/gnome-session.target.wants/apollo-headless.service ->
  ~/.config/systemd/user/apollo-headless.service`.
- `systemd-analyze --user verify` reported no issues for
  `apollo-headless.service` (output only unrelated pre-existing units).
- Actual `--uninstall` exit `0`: service stopped, unit disabled/removed,
  wants symlink removed, `sunshine` process gone.
- Re-install with `--start` exit `0`: active/enabled, `MainPID` running
  `/usr/local/bin/sunshine`, unit properties `WantedBy=gnome-session.target`,
  `PartOf=gnome-session.target`, `After=gnome-session.target
  graphical-session.target pipewire.service pipewire-pulse.service`.
- `systemctl --user list-dependencies gnome-session.target` lists
  `apollo-headless.service`.

### 2.3 Running Service, Web UI & Coexistence

- `apollo-headless.service` active (`ExecStartPre` waited for
  `org.gnome.Mutter.ScreenCast`, exited `0`; `MainPID` running installed binary).
- Apollo log (`~/.config/sunshine/sunshine.log`):
  - `Apollo version: 0.0.0.056cb6df`
  - `Found display [wayland-0]`
  - `Warning: Missing Wayland wire for wlr-export-dmabuf` (expected; GNOME
    uses Mutter PipeWire backend)
  - `Screencasting with Mutter PipeWire`
  - `Found H.264 encoder: h264_vaapi [vaapi]` (Intel iHD 26.1.2, LP mode)
  - `Configuration UI available at [https://localhost:47990]`
  - `Starting main loop`, `Avahi service ... successfully established`
- Listening sockets:
  - `sunshine`: `0.0.0.0:47984`, `0.0.0.0:47989`, `0.0.0.0:47990`, `0.0.0.0:48010`
  - `gnome-remote-desktop`: `*:3389` (service remained `active`)
- Web UI checks: `GET https://127.0.0.1:47990/` -> `307 Temporary Redirect`
  (`Location: /welcome`); `GET https://127.0.0.1:47990/welcome` -> `200`.
  *(Use GET; HEAD returned an expected TLS EOF from the embedded web server.)*
- While idle, Mutter `DisplayConfig` showed only physical `DP-1`; no `Meta-*`
  virtual monitor and no PipeWire capture session leaked.
- Stopping the service leaves no `sunshine` process, only port `3389` remains
  listening, and `gnome-remote-desktop` is still active.
- No existing `sunshine` package/service was present on this host; the
  fork-specific unit name and install steps never touch `sunshine.service`.

## 3. Startup Model Checks

- `gnome-session.target`, `graphical-session.target`, `pipewire.service`, and
  `pipewire-pulse.service` are active; `gnome-session.target` is the unit anchor
  (`WantedBy`/`PartOf`) and auto-start is confirmed by the enabled wants symlink.
- `Linger=yes` keeps the user manager active but does **not** create a GNOME
  session pre-login; the service therefore does not run at the GDM login screen
  unless auto-login (or a local/RDP login) starts the GNOME session. Target PC
  uses GDM automatic login, so the session and service start after boot.
- Live pre-login GDM test and full reboot were not performed in this session
  (would disrupt the active remote/agent session); they remain part of the
  manual checklist below.

## 4. Regression Evidence Carried Forward from Earlier Tasks

- `T-011` automated: `cursor-mode=1`, `1600×900`/`1920×1080` virtual sizing,
  2x reconnect, `SIGKILL` cleanup (`Meta-0`/node removed), `grd` port `3389`
  coexistence — **PASS**.
- `T-012`: single active session, reconnect, teardown — **PASS`
  (`T012_LIVE_CPP_TEST=PASS`).
- `T-013` / `T-013a`: live PipeWire capture with VAAPI encoder probe; frame
  layout hardening — **PASS** (`T013_LIVE_CPP_CAPTURE_TEST=PASS`;
  `PIPEWIRE_FRAME_HARDENING_TEST=PASS`).
- `T-014a`: pointer capability gating and absolute coordinate mapping on
  `1280×720`, `1024×768`, `1600×900` — **PASS** (`T014A_RESULT=PASS`).
- `T-014b`: host and virtual `.monitor` tone capture, sink availability,
  selection/restore — **PASS** (`T014B_RESULT=PASS`).

## 5. Manual QA Checklist

Interactive Moonlight/Artemis client and physical/lock-screen tests confirmed by user:

- [x] Pair a real Moonlight/Artemis client via Web UI `https://<host-ip>:47990` (Artemis `A57`).
- [x] Start **Desktop** (Layar 1 via `RecordMonitor`) and **Virtual Display** (Layar 2 via `RecordVirtual`).
- [x] Confirm video stream quality/latency and `h264_vaapi` / `hevc_vaapi` VBR usage (`REV-007`, stable without ~10.3s disconnect).
- [x] Confirm pointer/touchscreen movement on both Layar 1 and Layar 2 (`REV-008`, user confirmed `"oke sudah bisa"`).
- [ ] Optional live check: confirm audio playback on client from host sink and from Apollo virtual null sink *(automated `T-014b` PASS; not explicitly reported during manual confirmation)*.
- [x] Confirm clean virtual-display teardown after client disconnect.
- [x] `T-011` manual: lock-screen behavior (user confirmed: `"lock screen sudah"`).
- [x] `T-011` manual: boot/stream with physical monitor unplugged (user confirmed: `"cabut monitor sudah"`).
- [x] Coexistence sanity: `gnome-remote-desktop` on port `3389` remains active.

## 6. Known Notes / Limitations

- `Gamepad ds5 is disabled due to Permission denied` still appears at session
  start in the current login (supplementary `input`/`render` group membership
  takes effect after a fresh login/reboot; `/dev/uhid` is only for gamepads and
  does not affect MVP mouse/touch/keyboard/audio). Re-check after next login.
- `~/.config/sunshine/sunshine.conf` is set to `headless_mode = disabled`,
  `capture = pipewire`, `system_tray = disabled`, `min_log_level = info`
  (`Desktop` uses physical Layar 1; `Virtual Display` creates Layar 2 and falls
  back automatically when no physical monitor is connected).
- `intel-media-va-driver-non-free` (`26.1.2+ds1-1`) plus `REV-007` unlocked both
  **`h264_vaapi` VBR** and **`hevc_vaapi` VBR** (8-bit & 10-bit `p010le`) in
  normal encoding mode. Virtual-display still uses SHM capture (`ADR-008`);
  DMA-BUF zero-copy, metadata cursor mode, and pre-login GDM capture remain out
  of MVP scope.
- `PROJECT_FQDN` remains `dev.lizardbyte.app.Sunshine` per `ADR-006`.

## 7. Rollback Plan

```bash
./scripts/linux-headless/setup-user-service.sh --uninstall
# Optional: remove installed files
sudo rm -rf /usr/local/assets /usr/local/bin/sunshine /usr/local/bin/sunshine-0.0.0.056cb6df
```

Device permissions and udev rules from `T-010` are independent and can remain;
they do not overwrite upstream Sunshine rules (`60-apollo-uinput.rules`).

## 8. Gate Status

- **G5 (Implementation Validation):** PASS — script, guide, assets install, and
  service verified.
- **G6 (QA Approval):** **PASS** — automated QA PASS plus user confirmation of
  Artemis (`A57`) E2E (`Desktop`, `Virtual Display`, touchscreen both screens,
  `h264_vaapi` & `hevc_vaapi` VBR), physical monitor unplugged (`"cabut monitor
  sudah"`), and lock-screen behavior (`"lock screen sudah"`).
- **G7 (Release Approval):** **PASS** (MVP complete on `feat/linux-headless`,
  verified commit `688e9cc0`; deployment guide and rollback documented).
