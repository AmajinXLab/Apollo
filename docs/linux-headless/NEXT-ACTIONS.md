# Next Actions — AmajinXLab/Apollo Linux Headless

1. **[Priority 1]** (`T-008`) — Audit exact Ubuntu 26.04 build/runtime packages (`libpipewire-0.3-dev`, `sd-bus` vs `gio-2.0`, submodules) and draft `scripts/linux-headless/install-deps-ubuntu.sh`. Present package list before installing.
2. **[Priority 2]** (`T-009`) — Compile unmodified baseline Apollo on Ubuntu 26.04 (`cmake` + `ninja`) to verify toolchain readiness.
3. **[Priority 3]** (`T-010`) — Create & apply scoped `udev` rule (`99-apollo-uinput.rules`) and verify non-root access to both `/dev/uinput` and `/dev/dri/renderD128`.
4. **[Priority 4]** (`T-011`) — Test `RecordVirtual` edge cases (non-default resolution sizing, `embedded` cursor, lock screen, `SIGKILL` crash cleanup, `gnome-remote-desktop` coexistence) before coding `T-012` / `T-013`.
5. **[Optional]** Commit & push `docs/linux-headless/` on branch `feat/linux-headless` to `AmajinXLab/Apollo`.
