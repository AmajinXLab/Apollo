# Current State — AmajinXLab/Apollo Linux Headless

- **Last Updated:** 2026-12-20
- **Repository:** `https://github.com/AmajinXLab/Apollo` (local: `/home/jalaludinamd/src/Apollo`)
- **Active Branch:** `feat/linux-headless` (base: `adc5c5a0`)
- **Upstream Remote:** `https://github.com/ClassicOldSong/Apollo.git`
- **Active Phase:** Milestone M3 In Progress (`T-011` automated checks PASS; manual lock-screen/unplug check pending or ready to start `T-012`)
- **Gates Passed:** **G0**, **G1**, **G3**, **G4** (all Codex review findings `F-1`–`F-7` addressed)
- **Active Milestone:** M3 — Mutter ScreenCast Virtual Display & PipeWire Backend
- **Revision Queue Summary:** 0 `Queued`, 0 `Planned`, 0 `Done` (see `REVISIONS.md`)
- **Latest Verification Status:**
  - Phase 0 PoC (`poc_mutter_virtual.py`): **PASS** — `org.gnome.Mutter.ScreenCast` (`Version = 4`, `RecordVirtual`) delivered 10/10 `BGRx` frames (`1280×720`, `framerate=0/1`, `max-framerate=60/1`, DMA-BUF + SHM) and stopped cleanly.
  - Intel VAAPI Encode (`renderD128`, `iHD`): **`h264_vaapi` PASS**; **`hevc_vaapi` FAIL** (`No usable encoding entrypoint found`).
  - PipeWire Audio: **PASS** (`PulseAudio on PipeWire 1.6.2` active).
  - Systemd User Session: **PASS** (`Linger=yes`, user bus & `XDG_RUNTIME_DIR` active).
  - Dependencies & Submodules (`T-008`): **PASS** — `scripts/linux-headless/install-deps-ubuntu.sh` installed 145 packages cleanly; 11 Linux submodules initialized; `libavcodec.a` (`16M`) verified.
  - Apollo Baseline Build (`T-009`): **PASS** — GCC 15.2.0 + CMake 4.2.3 + Boost 1.89.0 (`FetchContent`) + Web UI (`4.26s`); 287/287 targets (`9m31s`); `./build/sunshine` (`32M`) `--help` exit 0.
  - Device Permissions (`T-010`): **PASS** — `60-apollo-uinput.rules` installed, `jalaludinamd` in `input` & `render`, non-root `os.open` PASS on `/dev/uinput` and `/dev/dri/renderD128`.
  - `RecordVirtual` Edge Cases (`T-011`, automated): **PASS** — `cursor-mode=1` (`embedded`) works; PipeWire caps negotiation auto-sizes `Meta-0` to `1600×900@60` (`8/8`, `5760000B`) and `1920×1080@60` (`8/8`, `8294400B`); 2x reconnect cycles PASS; `SIGKILL` crash cleanup auto-removed `Meta-0` & node `75` (restored `DP-1` to `180.0 Hz`); `gnome-remote-desktop` stayed `active` on port `3389`. *(Manual pending: lock screen & physical-monitor-unplugged test.)*
- **Active Blockers:** None.
- **Confirmed MVP Decisions (`T-007`, `ADR-007`):**
  1. DE scope: **GNOME Wayland only**.
  2. Codec scope: **H.264 VAAPI** (`renderD128`, `iHD`).
  3. `ADR-006`: Keep `PROJECT_FQDN` as `dev.lizardbyte.app.Sunshine` for MVP.
  4. `ADR-007`: Use `sd-bus` (`libsystemd-dev`) over `gio-2.0` for Mutter D-Bus integration.
  5. Cursor mode: **`embedded`** (`cursor-mode = 1`); multi-client: **single active virtual session**; no silent fallback claim to `kms`/`x11` when Mutter D-Bus is unavailable.
- **Next Step:** Either run manual `T-011` lock-screen/monitor-unplugged check or proceed directly to **`T-012`** (C++ `mutter_session_coordinator` via `sd-bus`).
