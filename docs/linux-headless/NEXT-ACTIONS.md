# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-012`) — Implement `mutter_session_coordinator` (`src/platform/linux/virtual_display.{h,cpp}`) using `sd-bus` (`ADR-007`), wired to `src/process.cpp` / `src/nvhttp.cpp` with single active session guard.
2. **[Priority 2]** (`T-013`) — Implement `pipewire_grab.cpp` (`platf::display_t` subclass) with VFR `0/1` + `max-framerate`, `cursor-mode = 1` (`embedded`), and Intel VAAPI H.264 encode (`renderD128`).
3. **[Priority 3]** (`T-011` manual, `T-014a`, `T-014b`) — Run lock-screen & physical-monitor-unplugged tests, verify `/dev/uinput` pointer coordinate mapping on `Meta-0`, and validate headless PipeWire audio end-to-end.
4. **[Optional]** Commit & push `T-011` doc updates on branch `feat/linux-headless`.
