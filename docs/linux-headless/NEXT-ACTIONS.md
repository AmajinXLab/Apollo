# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-014a`, `T-014b`) — Improve `/dev/uinput` capability check/logging in `src/platform/linux/input/inputtino.cpp`, verify absolute pointer coordinate mapping on `Meta-0`, and validate headless PipeWire audio sink/source capture. *(Capture hardening + SHM decision `T-013a`/`ADR-008` completed.)*
2. **[Priority 2]** (`T-015`) — Add `setup-user-service.sh` (`apollo-headless.service`), handle asset installation (`SUNSHINE_ASSETS_DIR` / `cmake --install`), document headless setup & `gnome-remote-desktop` coexistence, and run Gate G6/G7 QA walkthrough (including real Moonlight/Artemis test).
3. **[Priority 3]** (`T-011` manual) — Verify lock-screen & physical-monitor-unplugged behavior.
4. **[Optional]** Commit & push `T-013` implementation and updated `docs/linux-headless/` on branch `feat/linux-headless`.
