# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-011`) — Test `RecordVirtual` edge cases (non-default resolution sizing, `embedded` cursor, lock screen, `SIGKILL` crash cleanup, `gnome-remote-desktop` coexistence) before coding `T-012` / `T-013`.
2. **[Priority 2]** (`T-012`, `T-013`) — Implement `mutter_session_coordinator` (`sd-bus`) and `pipewire_grab.cpp` (`platf::display_t` subclass with VFR `0/1` + `max-framerate` and Intel VAAPI H.264 encode).
3. **[Priority 3]** (`T-014a`, `T-014b`) — Validate `/dev/uinput` pointer mapping + headless PipeWire audio end-to-end.
4. **[Optional]** Commit & push `T-010` scripts (`60-apollo-uinput.rules`, `setup-device-permissions.sh`) and updated `docs/linux-headless/` on branch `feat/linux-headless`.
