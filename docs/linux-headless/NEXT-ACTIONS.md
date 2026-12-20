# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-013`) — Implement `src/platform/linux/pipewire_grab.cpp` (`platf::display_t` subclass) with VFR `0/1` + `max-framerate`, `embedded` cursor, `pre_stop_callback` registration with `mutter_vdisplay`, and Intel VAAPI H.264 encode (`renderD128`).
2. **[Priority 2]** (`T-014a`, `T-014b`) — Validate `/dev/uinput` pointer coordinate mapping on `Meta-0` + improve `inputtino.cpp` check, and validate headless PipeWire audio end-to-end.
3. **[Priority 3]** (`T-011` manual, `T-015`) — Run lock-screen & physical-monitor-unplugged tests; add `setup-user-service.sh` (`apollo-headless.service`), guide, and Gate G6/G7 QA report.
4. **[Optional]** Commit & push `T-012` implementation and updated `docs/linux-headless/` on branch `feat/linux-headless`.
