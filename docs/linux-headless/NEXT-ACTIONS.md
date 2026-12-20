# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-015`) — After user approval, add `setup-user-service.sh` (`apollo-headless.service`), handle permanent asset installation (`SUNSHINE_ASSETS_DIR` / `cmake --install`), write headless setup guide, and run Gate G6/G7 clean-check + live Moonlight/Artemis QA (pointer/keyboard/scroll/audio playback + host/virtual sink capture, desktop app startup, `gnome-remote-desktop` port `3389` coexistence).
2. **[Priority 2]** (`T-011` manual) — Verify lock-screen & physical-monitor-unplugged behavior (can be folded into the `T-015` manual QA pass).
3. **[Priority 3]** — Commit & push the completed `T-014a`/`T-014b` implementation and updated `docs/linux-headless/` on branch `feat/linux-headless` once instructed.
4. **[Optional / low priority]** — Re-check `Gamepad ds5` `/dev/uhid` permission warning after a fresh user session (supplementary `input` group already added in `T-010`).
