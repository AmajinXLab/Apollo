# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-010`) — Create & apply scoped `udev` rule (`scripts/linux-headless/99-apollo-uinput.rules`) and verify non-root access to both `/dev/uinput` and `/dev/dri/renderD128`.
2. **[Priority 2]** (`T-011`) — Test `RecordVirtual` edge cases (non-default resolution sizing, `embedded` cursor, lock screen, `SIGKILL` crash cleanup, `gnome-remote-desktop` coexistence) before coding `T-012` / `T-013`.
3. **[Priority 3]** (`T-012`, `T-013`) — Implement `mutter_session_coordinator` (`sd-bus`) and `pipewire_grab.cpp` (`platf::display_t` subclass with VFR `0/1` + `max-framerate` and Intel VAAPI H.264 encode).
4. **[Optional]** Commit & push `scripts/linux-headless/install-deps-ubuntu.sh` and updated `docs/linux-headless/` on branch `feat/linux-headless`.
