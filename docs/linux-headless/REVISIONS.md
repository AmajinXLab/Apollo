# Revisions Log — AmajinXLab/Apollo Linux Headless

> Protocol (AIDF): Log all user revisions here as `Queued` first (no coding). Confirm whether there are more revisions, draft one consolidated plan (`Planned`), obtain explicit user approval, then execute the batch and verify (`Done`).

## Revision Queue & History

| ID | Date | Area / Module | Revision Summary | Batch Ref | Status | Verification / Notes |
| :--- | :--- | :--- | :--- | :--- | :--- | :--- |
| `REV-001` | 2026-12-20 | `src/platform/linux/pipewire_grab.cpp`, `src/platform/linux/pipewire_frame.h`, docs | Harden frame acceptance (F-2/F-4): reject incomplete/short/invalid-stride/out-of-range buffers without publishing partial frames; record `ADR-008` SHM-first capture decision and sync PRD/ARCHITECTURE | Batch-001 | `Done` | Build exit 0 (`sunshine-0.0.0.2156416b.dirty`); `PIPEWIRE_FRAME_HARDENING_TEST=PASS`; `./build/sunshine --help` exit 0 |

**Allowed Statuses:** `Queued` | `Planned` | `In Progress` | `Done` | `Deferred` | `Rejected`

---

## Consolidated Batch Plans

### Batch-001 — Capture Hardening + SHM-First Decision (`REV-001`)
- **Scope:** Add pure frame layout/copy helper (`pipewire_frame.h`); validate negotiated dimensions/fps; copy only complete frames in `pipewire_grab.cpp`; log throttled drops; record `ADR-008` and align PRD/ARCHITECTURE/task docs.
- **Out of Scope:** DMA-BUF import, input/audio work (`T-014a`/`T-014b`), service packaging (`T-015`).
- **Verification:** Standalone helper test (`PIPEWIRE_FRAME_HARDENING_TEST=PASS`), full Apollo build, `--help` smoke check.
- **Status:** `Done` (executed per user instruction "hardening + keputusan dulu").
