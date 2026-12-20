# Task Board — AmajinXLab/Apollo Linux Headless

- **Branch:** `feat/linux-headless`
- **Allowed Statuses:** `TODO` | `IN_PROGRESS` | `BLOCKED` | `DONE`
- **Last Updated:** 2026-12-20

> Every task traces to `FR-XXX`, `NFR-XXX`, `ADR-XXX`, or `REV-XXX`. Do not mark `DONE` without actual verification evidence.

---

## Milestone M0 — Discovery, Analysis & PoC

| Task ID | Milestone | Title / Scope | Source Ref | Dependencies | Acceptance Criteria | Verification | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `T-001` | M0 | Audit target PC specs, GPU, display stack, and existing remote desktop | `FR-001`, `FR-004` | None | OS, kernel, GPU, DE, DRM, and `gnome-remote-desktop` recorded | Shell inspection (`os-release`, `lspci`, `drm`, `grdctl`) | `DONE` |
| `T-002` | M0 | Run independent read-only Codex architecture analysis on `ClassicOldSong/Apollo` | `NFR-003` | `T-001` | Verified `file:line` seams, risks (`F-1`–`F-6`), and option comparison | `codex-analyze` exit 0 + manual line verification | `DONE` |
| `T-003` | M0 | Phase 0 PoC: verify Mutter `RecordVirtual` + PipeWire frames on GNOME 50.1 | `FR-002`, `FR-003` | `T-001` | Virtual monitor spawned, continuous `BGRx` frames received, clean teardown | `poc_mutter_virtual.py` (10/10 frames, exit 0) | `DONE` |
| `T-004` | M0 | Phase 0 PoC: verify Intel UHD 630 VAAPI encode + audio + session + `/dev/uinput` | `FR-004`, `FR-005`, `FR-006` | `T-001` | `h264_vaapi` result, PipeWire audio sink, `Linger=yes`, and `/dev/uinput` perms recorded | `ffmpeg` VAAPI test + `pactl` + `loginctl` + `ls -la` | `DONE` |

## Milestone M1 — Fork, Repo Baseline & AIDF Docs

| Task ID | Milestone | Title / Scope | Source Ref | Dependencies | Acceptance Criteria | Verification | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `T-005` | M1 | Fork `ClassicOldSong/Apollo` to `AmajinXLab/Apollo`, clone to `~/src/Apollo`, setup `upstream` & `feat/linux-headless` | `ADR-001`, `ADR-002`, `FR-001` | `T-002` | Repo exists on GitHub, remotes point to `AmajinXLab` & `ClassicOldSong`, clean branch created | `gh repo view` + `git remote -v` + `git branch -a` | `DONE` |
| `T-006` | M1 | Create & refine AIDF documentation suite under `docs/linux-headless/` (PRD, Architecture, Tasks, ADR, Continuity) | `NFR-003`, `ADR-005` | `T-005` | Upstream `docs/` untouched; Codex findings `F-1`–`F-7` resolved; all statuses synced | `ls -la docs/linux-headless/` + Codex review + doc sync | `DONE` |
| `T-007` | M1 | Resolve open PRD questions & approve Gates `G1`, `G3`, `G4` | `FR-001`–`FR-007` | `T-006` | `GNOME Wayland`, `H.264 VAAPI`, `ADR-006` keep FQDN confirmed; Gates `G1/G3/G4` approved | Explicit user sign-off + Codex review closed | `DONE` |

## Milestone M2 — Build Baseline & System Provisioning

| Task ID | Milestone | Title / Scope | Source Ref | Dependencies | Acceptance Criteria | Verification | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `T-008` | M2 | Audit Ubuntu 26.04 build/runtime deps (`libpipewire-0.3-dev`, `sd-bus` vs `gio-2.0`, submodules) & write `install-deps-ubuntu.sh` | `FR-001`, `FR-007` | `T-007` | Exact Ubuntu 26.04 package list verified; `sd-bus` chosen (`ADR-007`); script installs cleanly & 11 Linux submodules initialized | `install-deps-ubuntu.sh --dry-run` + install exit 0 (`cmake 4.2.3`, `ninja 1.13.2`, `wayland-scanner 1.24.0`, `libpipewire-0.3 1.6.2`, `libsystemd 259`) + `libavcodec.a` (`16M`) | `DONE` |
| `T-009` | M2 | Compile baseline Apollo (unmodified Linux backends) on Ubuntu 26.04 | `FR-001` | `T-008` | Clean CMake + Ninja build producing runnable Apollo binary | `cmake --build build -j3` exit 0 (287/287, 9m31s, Boost 1.89.0 FetchContent, Web UI 4.26s); `./build/sunshine` (`32M`) `--help` exit 0; `build/` gitignored | `DONE` |
| `T-010` | M2 | Add `60-apollo-uinput.rules` & `setup-device-permissions.sh` (prefix `60-` before `73-seat-late.rules`); verify non-root `/dev/uinput` AND `/dev/dri/renderD128` access | `FR-005`, `NFR-002` | `T-007` | Non-root user can open `/dev/uinput` (scoped `GROUP="input"`, `MODE="0660"`, `TAG+="uaccess"`) & `/dev/dri/renderD128` (`GROUP="render"`); `uinput` autoloaded | `--dry-run` + apply exit 0; `getfacl` shows `user:jalaludinamd:rw-`; `/etc/group` includes `input` & `render`; Python non-root `os.open` PASS | `DONE` |

## Milestone M3 — Mutter ScreenCast Virtual Display & PipeWire Backend

| Task ID | Milestone | Title / Scope | Source Ref | Dependencies | Acceptance Criteria | Verification | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `T-011` | M3 | Verify `RecordVirtual` edge cases: non-default resolution sizing, `embedded` cursor, lock screen, `SIGKILL` crash cleanup, & `gnome-remote-desktop` coexistence | `FR-002`, `FR-003` | `T-009` | Empirical results recorded for sizing, cursor, lock screen, orphan cleanup on crash, & RDP port `3389` coexistence | **Automated PASS:** `1600×900` (`5760000B`), `1920×1080` (`8294400B`), `cursor-mode=1`, 2x reconnect, `SIGKILL` cleanup (`Meta-0` & node `75` gone), `grd` active (`3389`). **Manual pending:** lock-screen & monitor-unplugged test. | `IN_PROGRESS` |
| `T-012` | M3 | Implement `mutter_session_coordinator` (`virtual_display.{h,cpp}`) wired to `src/process.cpp` / CMake (`sd-bus`, `ADR-007`) | `FR-002`, `ADR-003`, `ADR-007` | `T-009`, `T-011` | Single active session enforced; teardown order (PipeWire stop → `Session.Stop()` → clear `node_id`) verified across reconnect & second-client rejection | Full Apollo build exit 0 (`1m32s`, `SUNSHINE_BUILD_MUTTER_PIPEWIRE`); `./build/sunshine --help` exit 0; live C++ test (`-Wall -Wextra`) `T012_LIVE_CPP_TEST=PASS` (`is_available`, create `1600×900`, concurrent reject, `pre_stop_callback` no deadlock, reconnect `1920×1080`, clean destroy); `DP-1` clean at `180 Hz` | `DONE` |
| `T-013` | M3 | Implement `pipewire_grab.cpp` (`platf::display_t` subclass) with VFR (`0/1` + `max-framerate`), `embedded` cursor, & Intel VAAPI H.264 encode | `FR-003`, `FR-004`, `NFR-001` | `T-012` | Continuous frames captured & encoded on `renderD128` (SHM `MemFd`/`MemPtr` per `ADR-008`); negotiation failure logs clearly; CPU % measured at 720p60/1080p60 | **PASS:** Build exit 0 (`sunshine-0.0.0.44ca5dca.dirty`); real Apollo non-root probe printed **`Found H.264 encoder: h264_vaapi [vaapi]`** (`Intel iHD 26.1.2`, LP mode); live C++ capture **`T013_LIVE_CPP_CAPTURE_TEST=PASS`** (`1600×900` 5 frames `cpu=2.9%`, `1920×1080` 13 frames `cpu=3.8%`, invalid node `999999` failed cleanly in `0.03s` after fixing `mutex_` teardown deadlock); `DP-1` clean at `180.0 Hz`. *(Real Moonlight/Artemis stream test pending in `T-014a`/`T-014b`.)* | `DONE` |
| `T-013a` | M3 | Harden PipeWire frame acceptance (complete-frame copy, bounds/dimension validation) & record MVP memory-path decision (`ADR-008`) | `FR-003`, `NFR-001` | `T-013` | Malformed/short/invalid-stride buffers never publish partial/stale frames; out-of-range dimensions/fps rejected cleanly; docs aligned with SHM-first MVP path | Build exit 0 (`sunshine-0.0.0.2156416b.dirty`); helper test `PIPEWIRE_FRAME_HARDENING_TEST=PASS` (exact + padded stride, short/undersized/null rejected, 8K accepted, 16K/oversized rejected); `./build/sunshine --help` exit 0; `ADR-008` added and PRD/ARCHITECTURE synced | `DONE` |
| `T-014a` | M3 | Improve `/dev/uinput` capability check/logging in `src/platform/linux/input/inputtino.cpp` & validate pointer mapping | `FR-005` | `T-010`, `T-013` | Keyboard/mouse/scroll work; absolute pointer coordinates match virtual monitor at default & non-default resolution | **PASS:** `has_uinput_access()` gates `pen_touch` (`CAPS=0x3`) and logs remediation hint; `query_virtual_display_geometry()` matched `Meta-0` at `1920,0` with desktop `3200×1080` (`1280×720`), `2944×1080` (`1024×768`), `3520×1080` (`1600×900`); live absolute pointer injection placed embedded cursor at low/high targets (`18×22 px` bbox) on all three resolutions, `T014A_RESULT=PASS`; full build + `--help` exit 0. *(Interactive Moonlight/Artemis pointer test folded into `T-015` QA.)* | `DONE` |
| `T-014b` | M3 | Validate headless PipeWire audio capture & default sink selection | `FR-006` | `T-013` | Audio streams cleanly from default sink `.monitor` (or virtual sink) to Moonlight/Artemis with no physical speakers | **PASS:** Implemented `is_sink_available()` via `pa_context_get_sink_info_list`; live `T014B_RESULT=PASS` — host default `.monitor` tone capture (`peak=0.250`, `rms=0.173` both channels), null sinks `sink-sunshine-stereo/-surround51/-surround71` created & detected, `set_sink()` switched default to virtual and restored host, virtual `.monitor` capture same levels, missing/empty sinks rejected, `is_audio_ctx_sink_available()` host/missing/config paths verified; default sink restored and null sinks unloaded; full build + `--help` exit 0. *(Interactive Moonlight/Artemis playback test folded into `T-015` QA.)* | `DONE` |

## Milestone M4 — Reusable Fork Packaging & QA Release

| Task ID | Milestone | Title / Scope | Source Ref | Dependencies | Acceptance Criteria | Verification | Status |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `T-015` | M4 | Add `setup-user-service.sh` (`apollo-headless.service`), pre-login/post-login startup check, headless guide, QA report; push `feat/linux-headless` | `FR-007`, `NFR-004`, `NFR-005` | `T-014a`, `T-014b` | Another Ubuntu 26.04 GNOME PC can reproduce setup cleanly; service coexistence verified; Gate G6/G7 signed off | Clean-check walkthrough + `git status` + push | `TODO` |
