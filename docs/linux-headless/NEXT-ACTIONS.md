# Next Actions — AmajinXLab/Apollo Linux Headless

All MVP milestones (**M0–M4**, `T-001`–`T-015`) and Gates (**G0, G1, G3, G4, G5, G6, G7**) are complete on `feat/linux-headless`.

## Optional Post-MVP Follow-ups
1. **[Optional — Reuse on Another PC]** Reproduce setup on another Ubuntu 26.04 GNOME Wayland machine following `docs/linux-headless/HEADLESS-GUIDE.md` (`install-deps-ubuntu.sh`, `setup-device-permissions.sh`, `setup-user-service.sh`).
2. **[Optional — Sanity Checks]** Live audio playback check on Artemis (`A57`) if not yet tested (automated `T-014b` already PASS), and re-check `Gamepad ds5` `/dev/uhid` warning after next login.
3. **[Optional — Release Hygiene]** Open a PR / merge `feat/linux-headless` or create a release tag when ready.

## Completed
- **[Done]** `T-011` & `T-015` manual QA closed: user confirmed physical monitor unplugged (`"cabut monitor sudah"`) and lock-screen behavior (`"lock screen sudah"`), closing Gates **G6** and **G7**.
- **[Done]** `REV-004`–`REV-008` committed & pushed on `feat/linux-headless` (`688e9cc0`): `Desktop` (`RecordMonitor` Layar 1) vs `Virtual Display` (`RecordVirtual` Layar 2) separation, duplicate `Low Res Desktop` removal, FFmpeg 7.1 `frame_sent` guard, Intel `intel-media-va-driver-non-free` + `vaapi.cpp` VBR/CBR entrypoint selection (`low_power = 0`, `h264_vaapi` & `hevc_vaapi` VBR active), and `inputtino_touch.cpp`/`inputtino_pen.cpp` `offset_x/y` coordinate translation. Verified live on Artemis (`A57`) with user confirmation (`"oke sudah bisa"`).
- **[Done]** `T-015` automated work committed & pushed on `feat/linux-headless`: `setup-user-service.sh`, `HEADLESS-GUIDE.md`, `QA-REPORT.md`, AIDF docs; assets installed to `/usr/local`; service verified active/enabled (`min_log_level = info`).
