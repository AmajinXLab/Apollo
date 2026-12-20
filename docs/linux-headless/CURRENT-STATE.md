# Current State — AmajinXLab/Apollo Linux Headless

- **Last Updated:** 2026-12-20
- **Repository:** `https://github.com/AmajinXLab/Apollo` (local: `/home/jalaludinamd/src/Apollo`)
- **Active Branch:** `feat/linux-headless` (base: `adc5c5a0`)
- **Upstream Remote:** `https://github.com/ClassicOldSong/Apollo.git`
- **Active Phase:** Milestone M3 In Progress (`T-013` & `T-013a` DONE; `T-014a`/`T-014b` next)
- **Gates Passed:** **G0**, **G1**, **G3**, **G4** (all Codex review findings `F-1`–`F-7` addressed)
- **Active Milestone:** M3 — Mutter ScreenCast Virtual Display & PipeWire Backend
- **Revision Queue Summary:** 0 `Queued`, 0 `Planned`, 0 `Done` (see `REVISIONS.md`)
- **Latest Verification Status:**
  - Phase 0 PoC (`poc_mutter_virtual.py`): **PASS** — `org.gnome.Mutter.ScreenCast` (`Version = 4`, `RecordVirtual`) delivered 10/10 `BGRx` frames (`1280×720`, `framerate=0/1`, `max-framerate=60/1`, DMA-BUF + SHM) and stopped cleanly.
  - Intel VAAPI Encode (`renderD128`, `iHD`): **`h264_vaapi` PASS**; **`hevc_vaapi` FAIL** (`No usable encoding entrypoint found`).
  - PipeWire Audio: **PASS** (`PulseAudio on PipeWire 1.6.2` active).
  - Systemd User Session: **PASS** (`Linger=yes`, user bus & `XDG_RUNTIME_DIR` active).
  - Dependencies & Submodules (`T-008`): **PASS** — 145 packages installed; 11 Linux submodules initialized; `libavcodec.a` (`16M`) verified.
  - Apollo Baseline Build (`T-009`): **PASS** — GCC 15.2.0 + CMake 4.2.3 + Boost 1.89.0 (`FetchContent`) + Web UI; 287/287 targets (`9m31s`).
  - Device Permissions (`T-010`): **PASS** — `60-apollo-uinput.rules` installed, `jalaludinamd` in `input` & `render`, non-root `os.open` PASS on `/dev/uinput` and `/dev/dri/renderD128`.
  - `RecordVirtual` Edge Cases (`T-011`, automated): **PASS** — `cursor-mode=1`, `1600×900` & `1920×1080`, 2x reconnect, `SIGKILL` cleanup, `grd` active (`3389`). *(Manual pending: lock screen & physical-monitor-unplugged test.)*
  - Mutter `virtual_display` Coordinator (`T-012`): **PASS** — `src/platform/linux/virtual_display.{h,cpp}` (`sd-bus`, `SUNSHINE_BUILD_MUTTER_PIPEWIRE`), `T012_LIVE_CPP_TEST=PASS`.
  - PipeWire Capture & VAAPI Probe (`T-013`): **PASS** — `src/platform/linux/pipewire_grab.cpp` + `misc.cpp` (`MUTTER_PIPEWIRE`). Full Apollo build exit 0 (`sunshine-0.0.0.44ca5dca.dirty`); real non-root Apollo startup printed **`Found H.264 encoder: h264_vaapi [vaapi]`** (`Intel iHD 26.1.2`, LP mode); live C++ test `T013_LIVE_CPP_CAPTURE_TEST=PASS` (`1600×900` `cpu=2.9%`, `1920×1080` `cpu=3.8%`, invalid node `999999` failed cleanly in `0.03s`). Fixed init-error `mutex_` teardown deadlock caught by harness. *(Deployment note: `SUNSHINE_ASSETS_DIR=/usr/local/assets` must be installed via `cmake --install` or configured in M4 so shaders are present.)*
  - Capture Hardening & SHM Decision (`T-013a`, `ADR-008`): **PASS** — `pipewire_frame.h` validates dimensions/overflow (`≤16384 px`, `≤512 MiB`, fps `≤1000`) before D-Bus session creation and copies only complete frames; malformed/short/invalid-stride buffers are dropped with throttled warning and do not advance `staging_seq_`. Build exit 0 (`sunshine-0.0.0.2156416b.dirty`); helper test `PIPEWIRE_FRAME_HARDENING_TEST=PASS` (exact + padded stride, short/undersized/null rejected, 8K accepted); `./build/sunshine --help` exit 0. MVP capture path decided: SHM `MemFd`/`MemPtr`; DMA-BUF deferred post-MVP.
- **Active Blockers:** None.
- **Confirmed MVP Decisions (`T-007`, `ADR-007`):**
  1. DE scope: **GNOME Wayland only**.
  2. Codec scope: **H.264 VAAPI** (`renderD128`, `iHD`).
  3. `ADR-006`: Keep `PROJECT_FQDN` as `dev.lizardbyte.app.Sunshine` for MVP.
  4. `ADR-007`: Use `sd-bus` (`libsystemd-dev`) over `gio-2.0` for Mutter D-Bus integration.
  5. `ADR-008`: SHM (`MemFd`/`MemPtr`) is the supported MVP capture path; DMA-BUF zero-copy deferred post-MVP.
  6. Cursor mode: **`embedded`** (`cursor-mode = 1`); multi-client: **single active virtual session**; no silent fallback claim to `kms`/`x11` when Mutter D-Bus is unavailable.
- **Next Step:** Execute **`T-014a` & `T-014b`** — improve `/dev/uinput` capability check/logging in `inputtino.cpp`, verify pointer coordinate mapping on `Meta-0`, and validate headless PipeWire audio end-to-end (plus note `Gamepad ds5` warning seen during probe: user session group reload after `T-010`).
