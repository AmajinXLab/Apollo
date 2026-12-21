# Next Actions — AmajinXLab/Apollo Linux Headless

All MVP milestones (**M0–M4**, `T-001`–`T-015`) and Gates (**G0, G1, G3, G4, G5, G6, G7**) are complete on `feat/linux-headless`.

## Optional Post-MVP Follow-ups
1. **[Optional — Network / Router]** Enable UPnP/NAT-PMP or forward UDP `41641` → `192.168.1.208:41641` on router `192.168.1.1` so mobile Tailscale clients (`samsungs-jalaludinamd`) can connect `Direct` instead of `DERP(sin)` `55–130 ms`.
2. **[Optional — Reuse on Another PC]** Reproduce setup on another Ubuntu 26.04 GNOME Wayland machine following `docs/linux-headless/HEADLESS-GUIDE.md` (`install-deps-ubuntu.sh`, `setup-device-permissions.sh`, `setup-user-service.sh`).
3. **[Optional — Sanity Checks]** Live audio playback check on Artemis (`A57`) if not yet tested (automated `T-014b` already PASS), and re-check `Gamepad ds5` `/dev/uhid` warning after next login.
4. **[Optional — Release Hygiene]** Open a PR / merge `feat/linux-headless`, create a release tag, or package a `.deb` installer when ready.

## Completed
- **[Done]** `Batch-006` P1 (`REV-013`–`REV-015`) & `Batch-008` (`REV-020`–`REV-022`) committed & pushed on `feat/linux-headless`: HiDPI physical/logical separation, skip 3× PipeWire node probe on connect (`242 ms` probe, `0×` node open/close), DMA-BUF runtime renegotiation & seamless SHM fallback, 6-buffer headroom + lease telemetry, script hardening (`NoNewPrivileges=yes`, dynamic `renderD*`, `--no-linger`, `apt-cache show`), CMake min-version constraints, and `HEADLESS-GUIDE.md` sync. All 22 revisions (`REV-001`–`REV-022`) complete (`0 Queued`).
- **[Done]** `Batch-006` P0 (`REV-009`–`REV-012`) & `Batch-007` Tier 1/2 (`REV-016`–`REV-019`) committed & pushed on `feat/linux-headless`: DMA-BUF zero-copy (`Y_TILED` → `va_vram_t` + automatic SHM fallback), VAAPI speed preset level 7, O(1) double-buffer SHM + atomic timestamp, 5s debug pacing telemetry, and concurrency/lifecycle hardening. Live client screenshot verified **`1920x1080 @ 100.14 FPS` (HEVC)**, host processing latency **`5.3 / 6.8 / 5.7 ms`** (min/max/avg), **`0.00%`** dropped frames, UFO Test **`100.053 Hz`**, host CPU **`39%`**.
- **[Done]** `T-011` & `T-015` manual QA closed: user confirmed physical monitor unplugged (`"cabut monitor sudah"`) and lock-screen behavior (`"lock screen sudah"`), closing Gates **G6** and **G7**.
- **[Done]** `REV-004`–`REV-008` committed & pushed on `feat/linux-headless` (`688e9cc0`): `Desktop` (`RecordMonitor` Layar 1) vs `Virtual Display` (`RecordVirtual` Layar 2) separation, duplicate `Low Res Desktop` removal, FFmpeg 7.1 `frame_sent` guard, Intel `intel-media-va-driver-non-free` + `vaapi.cpp` VBR/CBR entrypoint selection (`low_power = 0`, `h264_vaapi` & `hevc_vaapi` VBR active), and `inputtino_touch.cpp`/`inputtino_pen.cpp` `offset_x/y` coordinate translation. Verified live on Artemis (`A57`) with user confirmation (`"oke sudah bisa"`).
- **[Done]** `T-015` automated work committed & pushed on `feat/linux-headless`: `setup-user-service.sh`, `HEADLESS-GUIDE.md`, `QA-REPORT.md`, AIDF docs; assets installed to `/usr/local`; service verified active/enabled (`min_log_level = info`).
