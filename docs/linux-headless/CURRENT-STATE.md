# Current State — AmajinXLab/Apollo Linux Headless

- **Last Updated:** 2026-12-20
- **Repository:** `https://github.com/AmajinXLab/Apollo` (local: `/home/jalaludinamd/src/Apollo`)
- **Active Branch:** `feat/linux-headless` (base: `adc5c5a0`)
- **Upstream Remote:** `https://github.com/ClassicOldSong/Apollo.git`
- **Active Phase:** Milestone M2 In Progress (`T-008` & `T-009` done; `T-010` next)
- **Gates Passed:** **G0**, **G1**, **G3**, **G4** (all Codex review findings `F-1`–`F-7` addressed)
- **Active Milestone:** M2 — Build Baseline & System Provisioning
- **Revision Queue Summary:** 0 `Queued`, 0 `Planned`, 0 `Done` (see `REVISIONS.md`)
- **Latest Verification Status:**
  - Phase 0 PoC (`poc_mutter_virtual.py`): **PASS** — `org.gnome.Mutter.ScreenCast` (`Version = 4`, `RecordVirtual`) delivered 10/10 `BGRx` frames (`1280×720`, `framerate=0/1`, `max-framerate=60/1`, DMA-BUF + SHM) and stopped cleanly.
  - Intel VAAPI Encode (`renderD128`, `iHD`): **`h264_vaapi` PASS**; **`hevc_vaapi` FAIL** (`No usable encoding entrypoint found`).
  - PipeWire Audio: **PASS** (`PulseAudio on PipeWire 1.6.2` active).
  - Systemd User Session: **PASS** (`Linger=yes`, user bus & `XDG_RUNTIME_DIR` active).
  - Dependencies & Submodules (`T-008`): **PASS** — `scripts/linux-headless/install-deps-ubuntu.sh` installed 145 packages cleanly (`cmake 4.2.3`, `ninja 1.13.2`, `wayland-scanner 1.24.0`, `libpipewire-0.3 1.6.2`, `libsystemd 259`); 11 Linux submodules initialized; `third-party/build-deps/dist/Linux-x86_64/lib/libavcodec.a` (`16M`) verified.
  - Apollo Baseline Build (`T-009`): **PASS** — GCC 15.2.0 + CMake 4.2.3 (`-DSUNSHINE_ENABLE_CUDA=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5`) + Boost 1.89.0 (`FetchContent`) + Node v26.15.0 Web UI (`4.26s`); 287/287 targets built in `9m31s`; `./build/sunshine` (`32M`, `sunshine-0.0.0.d2f3e144`) `--help` exit 0; `build/` ignored by git. *(Note: `cmake` printed `Package 'systemd' not found` / `Package 'udev' not found` for pkg-config install-path checks; non-fatal.)*
  - `/dev/uinput`: **GAP** (`crw------- root:root`, no custom udev rule yet).
  - `/dev/dri/renderD128`: Accessible to active session; verify non-root service ACL in `T-010`.
- **Active Blockers:** None.
- **Confirmed MVP Decisions (`T-007`, `ADR-007`):**
  1. DE scope: **GNOME Wayland only**.
  2. Codec scope: **H.264 VAAPI** (`renderD128`, `iHD`).
  3. `ADR-006`: Keep `PROJECT_FQDN` as `dev.lizardbyte.app.Sunshine` for MVP.
  4. `ADR-007`: Use `sd-bus` (`libsystemd-dev`) over `gio-2.0` for Mutter D-Bus integration.
  5. Cursor mode: **`embedded`** (`cursor-mode = 1`); multi-client: **single active virtual session**; no silent fallback claim to `kms`/`x11` when Mutter D-Bus is unavailable.
- **Next Step:** Run **`T-010`** — create & apply scoped `udev` rule (`99-apollo-uinput.rules`) and verify non-root access to `/dev/uinput` and `/dev/dri/renderD128`.
