# Session Log — AmajinXLab/Apollo Linux Headless

## 2026-12-20 — Session 1
- **Focus:** Repo evaluation, Codex architecture analysis, Phase 0 live PoC, fork & clone to `~/src/Apollo`, and AIDF documentation baseline.
- **Completed & Verified:**
  - `T-001` (`DONE`): Inspected Ubuntu 26.04.1 LTS, Kernel `7.0.0-48-generic`, i3-8100T, 7.5 GiB RAM, Intel UHD 630 (`i915`, `renderD128`), GNOME Shell 50.1 (Mutter 18), PipeWire 1.6.2, `gnome-remote-desktop 50.2` (port `3389`), `vkms.ko.zst`.
  - `T-002` (`DONE`): Ran read-only `codex-analyze` on temporary shallow clone; verified findings `F-1`–`F-6` against actual source (corrected `PROJECT_FQDN` path from `cmake/targets/linux.cmake` to `CMakeLists.txt:13`).
  - `T-003` (`DONE`): Executed live Mutter `RecordVirtual` + PipeWire PoC (`poc_mutter_virtual.py`): `node_id=98`, `BGRx`/`BGRA` with DMA-BUF modifiers + SHM, variable framerate (`0/1`, `max-framerate=60/1`), 10/10 frames captured (`3686400 bytes` each) in `2.35s`, clean session stop.
  - `T-004` (`DONE`): Tested Intel VAAPI (`iHD_drv_video.so`): `h264_vaapi` **OK** (1280×720@60), `hevc_vaapi` **FAILED** (missing encoding entrypoint on default free driver). Verified PipeWire audio sink, `Linger=yes`, and `/dev/uinput` (`crw------- root:root`).
  - `T-005` (`DONE`): Forked `ClassicOldSong/Apollo` → `AmajinXLab/Apollo`, cloned to `/home/jalaludinamd/src/Apollo`, added `upstream` remote, created branch `feat/linux-headless`, deleted temporary scratch clone `Apollo-ref`.
  - `T-006` (`DONE`): Created AIDF documentation suite under `docs/linux-headless/` (`PRD.md`, `ARCHITECTURE.md`, `TASKS.md`, `DECISION-LOG.md`, `REVISIONS.md`, `CURRENT-STATE.md`, `NEXT-ACTIONS.md`, `SESSION-LOG.md`) and refined all docs per Codex read-only review (`F-1`–`F-7`).
  - `T-007` (`DONE`): Confirmed MVP decisions (`GNOME Wayland only`, `H.264 VAAPI`, `ADR-006` keep `PROJECT_FQDN = dev.lizardbyte.app.Sunshine`), set `embedded` cursor & single active virtual session, and synced all status documents. Gates `G0`, `G1`, `G3`, `G4` passed. Committed & pushed baseline docs (`d2f3e144`).
  - `T-008` (`DONE`): Created `scripts/linux-headless/install-deps-ubuntu.sh` (`--dry-run` verified, 145 packages installed cleanly: `cmake 4.2.3`, `ninja 1.13.2`, `wayland-scanner 1.24.0`, `libpipewire-0.3 1.6.2`, `libsystemd 259`). Initialized 11 Linux submodules; verified `third-party/build-deps/dist/Linux-x86_64/lib/libavcodec.a` (`16M`). Recorded `ADR-007` (`sd-bus` over `gio-2.0`).
  - `T-009` (`DONE`): Configured (`34.7s`, Boost 1.89.0 `FetchContent`, `-DSUNSHINE_ENABLE_CUDA=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5`) and built unmodified baseline Apollo (`cmake --build build -j3`, 287/287 targets in `9m31s`, Web UI built in `4.26s` on Node v26.15.0). Verified `./build/sunshine` (`32M`, `sunshine-0.0.0.d2f3e144`) `--help` exits 0; `build/` ignored by git.
- **Revisions Logged / Completed:** None.
- **Decisions Recorded:** `ADR-001`–`ADR-007` (all `Accepted`).
- **Verification Evidence:** All M2 `T-008` & `T-009` commands exited 0. Non-fatal CMake note: pkg-config modules `systemd` and `udev` were not found during configure (only `libsystemd 259` is installed). Note: running `./build/sunshine --version` printed a harmless missing `/usr/local/assets/apps.json` copy warning; `--help` exited 0 cleanly.
- **Handoff Notes:** Ready for `T-010` (`99-apollo-uinput.rules` + non-root `/dev/uinput` & `/dev/dri/renderD128` verification).
