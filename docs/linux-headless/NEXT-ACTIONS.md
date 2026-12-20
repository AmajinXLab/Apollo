# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1 — Manual QA]** Complete the manual checklist in `QA-REPORT.md`: pair a real Moonlight/Artemis client, confirm pointer/keyboard/scroll, video (`h264_vaapi`) quality, audio playback from host and virtual `.monitor` sinks, teardown without orphan `Meta-*`, and `gnome-remote-desktop` port `3389` coexistence. This is the remaining prerequisite for Gate G6 (QA Approval) and G7 (Release Approval).
2. **[Priority 2 — Manual T-011]** Verify lock-screen behavior and physical-monitor-unplugged boot/stream (and optional full reboot confirming GDM auto-login starts `apollo-headless.service`).
3. **[Priority 3 — Optional]** Re-check `Gamepad ds5` `/dev/uhid` permission warning after a fresh login (supplementary `input` group already added in `T-010`); not a blocker for mouse/keyboard/audio MVP.
4. **[Done]** `T-015` automated work committed & pushed on `feat/linux-headless`: `setup-user-service.sh`, `HEADLESS-GUIDE.md`, `QA-REPORT.md`, AIDF docs; assets installed to `/usr/local`; service verified active/enabled.
