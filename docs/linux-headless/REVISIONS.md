# Revisions Log — AmajinXLab/Apollo Linux Headless

> Protocol (AIDF): Log all user revisions here as `Queued` first (no coding). Confirm whether there are more revisions, draft one consolidated plan (`Planned`), obtain explicit user approval, then execute the batch and verify (`Done`).

## Revision Queue & History

| ID | Date | Area / Module | Revision Summary | Batch Ref | Status | Verification / Notes |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `REV-001` | 2026-12-20 | `src/platform/linux/pipewire_grab.cpp`, `src/platform/linux/pipewire_frame.h`, docs | Harden frame acceptance (F-2/F-4): reject incomplete/short/invalid-stride/out-of-range buffers without publishing partial frames; record `ADR-008` SHM-first capture decision and sync PRD/ARCHITECTURE | Batch-001 | `Done` | Build exit 0 (`sunshine-0.0.0.2156416b.dirty`); `PIPEWIRE_FRAME_HARDENING_TEST=PASS`; `./build/sunshine --help` exit 0 |
| `REV-002` | 2026-12-20 | `src/platform/linux/input/inputtino*.{h,cpp}`, `src/platform/linux/virtual_display.{h,cpp}`, `src/platform/linux/pipewire_grab.cpp`, `src/platform/linux/audio.cpp`, docs | Complete `T-014a`/`T-014b`: `/dev/uinput` capability gating/logging, virtual-monitor geometry query + absolute pointer offset translation, PipeWire sink availability check, and live validation of pointer mapping & headless audio capture | Batch-002 | `Done` | Full build exit 0 + `--help` exit 0; `T014A_RESULT=PASS` on `1280×720`/`1024×768`/`1600×900`; `T014B_RESULT=PASS` (host + virtual `.monitor` tone capture, availability checks, sink restore) |

**Allowed Statuses:** `Queued` | `Planned` | `In Progress` | `Done` | `Deferred` | `Rejected`

---

## Consolidated Batch Plans

### Batch-001 — Capture Hardening + SHM-First Decision (`REV-001`)
- **Scope:** Add pure frame layout/copy helper (`pipewire_frame.h`); validate negotiated dimensions/fps; copy only complete frames in `pipewire_grab.cpp`; log throttled drops; record `ADR-008` and align PRD/ARCHITECTURE/task docs.
- **Out of Scope:** DMA-BUF import, input/audio work (`T-014a`/`T-014b`), service packaging (`T-015`).
- **Verification:** Standalone helper test (`PIPEWIRE_FRAME_HARDENING_TEST=PASS`), full Apollo build, `--help` smoke check.
- **Status:** `Done` (executed per user instruction "hardening + keputusan dulu").

### Batch-002 — Input Pointer Mapping + Headless Audio Validation (`REV-002`)
- **Scope:** Implement `/dev/uinput` capability check/logging (`T-014a`); query Mutter `DisplayConfig` for `Meta-*` virtual-monitor offset/desktop extents and translate absolute pointer coordinates through `touch_port_t`; treat Mutter cursor-only zero-size PipeWire chunks as no-op; implement `is_sink_available()` via `pa_context_get_sink_info_list` (`T-014b`); validate live pointer mapping and host/virtual sink monitor audio capture; sync AIDF docs.
- **Out of Scope:** `T-015` packaging/service/guide, commit/push (awaiting user instruction), interactive Moonlight/Artemis client QA (folded into `T-015`), manual lock-screen/unplugged test (`T-011`).
- **Verification:** Full Apollo build exit 0 + `./build/sunshine --help` exit 0; `T014A_RESULT=PASS` for `1280×720`, `1024×768`, `1600×900`; `T014B_RESULT=PASS` for host & virtual `.monitor` tone capture, sink availability/selection/restore; `git diff --check` clean; live state restored (`DP-1` clean, default sink restored, no null sinks/orphans).
- **Status:** `Done`.
