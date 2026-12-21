# Decision Log — AmajinXLab/Apollo Linux Headless

> Records all non-trivial product, architectural, workflow, and tooling decisions (`ADR-XXX`).

---

## ADR-001 — Fork `ClassicOldSong/Apollo` Under `AmajinXLab` Organization
- **Date:** 2026-12-20
- **Status:** `Accepted`
- **Linked Ref:** `FR-001`, `FR-007`, `NFR-004`
- **Context:** The user wants to modify Apollo for Linux headless remote desktop and reuse it across other PCs. `Jalalamd` is an active `admin` of the `AmajinXLab` GitHub organization.
- **Options Considered:**
  1. Local `git clone` only — Fast, but harder to share/reuse across PCs and back up C++ changes.
  2. Fork to `Jalalamd/Apollo` — Personal namespace.
  3. Fork to `AmajinXLab/Apollo` — Organized under the lab org, keeps GPL-3.0 open-source compliance, easy reuse across PCs.
- **Decision:** Fork `ClassicOldSong/Apollo` → `AmajinXLab/Apollo` (keeping repository name `Apollo`), track upstream via `upstream` remote, and develop on branch `feat/linux-headless`.
- **Consequences & Trade-offs:** Public GPL-3.0 fork means all distributed modifications remain open-source and upstream attribution is preserved.

## ADR-002 — Clone Location at `/home/jalaludinamd/src/Apollo`
- **Date:** 2026-12-20
- **Status:** `Accepted`
- **Linked Ref:** `NFR-003`
- **Context:** `~/Project-Program` is synced via Syncthing (`.stfolder`, `.stignore-shared`). Cloning a C++ repo with submodules and large `build/` artifacts inside Syncthing would waste bandwidth and risk conflicts.
- **Options Considered:**
  1. `~/.gemini/antigravity/scratch/Apollo` — Rejected by user.
  2. `~/Project-Program/Apollo` — Convenient, but requires Syncthing ignore rules.
  3. `~/src/Apollo` — Standard Linux convention for source-compiled software, outside Syncthing, short path without spaces.
- **Decision:** Clone to `/home/jalaludinamd/src/Apollo`.
- **Consequences & Trade-offs:** Clean separation from Syncthing; user should set `/home/jalaludinamd/src/Apollo` as the active workspace in Antigravity.

## ADR-003 — Choose Mutter `RecordVirtual` + PipeWire Over `VKMS + kmsgrab` as Primary GNOME Backend
- **Date:** 2026-12-20
- **Status:** `Accepted` *(subject to Gate G3 final confirmation)*
- **Linked Ref:** `FR-002`, `FR-003`, `FR-004`
- **Context:** Target PC runs Ubuntu 26.04.1 LTS with GNOME Shell 50.1 (Mutter 18) and Intel UHD 630 (`i915`). Codex analysis (`F-3`) flagged that `VKMS` and `i915` (`renderD128`) are separate DRM devices with unverified Mutter adoption and cross-device DMA-BUF import. Phase 0 PoC then proved `org.gnome.Mutter.ScreenCast` (`Version = 4`, `RecordVirtual`) works live on GNOME 50.1 with PipeWire `BGRx` frames (`DMA-BUF` + SHM) and Intel `h264_vaapi` works on `renderD128`.
- **Options Considered:**
  1. `VKMS + kmsgrab + VAAPI` — High uncertainty (multi-DRM device, `CAP_SYS_ADMIN`, unverified Mutter adoption).
  2. `Mutter ScreenCast (RecordVirtual) + PipeWire + VAAPI` — Empirically proven in Phase 0; no `CAP_SYS_ADMIN`; dynamic client resolution/FPS possible.
  3. Headless `sway`/`wlroots` or `gamescope` — Strong multi-DE portability option, deferred to post-MVP if non-GNOME PCs are needed.
- **Decision:** Adopt Mutter `RecordVirtual` + PipeWire + `h264_vaapi` for MVP on GNOME Wayland.
- **Consequences & Trade-offs:** Must negotiate variable framerate (`framerate=0/1` + `max-framerate`). Specific to GNOME/Mutter; existing `wlr`/`kms`/`x11` backends stay intact for other DEs.

## ADR-004 — Run Apollo as a Non-Root `systemd --user` Service
- **Date:** 2026-12-20
- **Status:** `Accepted` *(subject to `T-011` lock/login test)*
- **Linked Ref:** `FR-005`, `NFR-002`
- **Context:** Mutter D-Bus (`org.gnome.Mutter.ScreenCast`) and PipeWire belong to the user session (`DBUS_SESSION_BUS_ADDRESS`, `XDG_RUNTIME_DIR`). Target user already has `Linger=yes`.
- **Options Considered:**
  1. System daemon (root) — Lacks user Wayland socket & session D-Bus; excessive privilege.
  2. `systemd --user` service + scoped `udev` rule for `/dev/uinput` — Direct access to Mutter & PipeWire with least privilege.
- **Decision:** Target `systemd --user` service model for MVP.
- **Consequences & Trade-offs:** Requires `udev` rule for `/dev/uinput` (currently `crw------- root:root`) and separate validation for GDM pre-login / lock screen behavior (`T-011`).

## ADR-005 — Isolate AIDF Docs in `docs/linux-headless/`
- **Date:** 2026-12-20
- **Status:** `Accepted`
- **Linked Ref:** `NFR-003`
- **Context:** Upstream Apollo already uses `docs/` for Doxygen/reference documentation (`Doxyfile`, `api.md`, `building.md`, etc.).
- **Decision:** Store all AIDF project-management docs (`PRD.md`, `ARCHITECTURE.md`, `TASKS.md`, `DECISION-LOG.md`, `REVISIONS.md`, `CURRENT-STATE.md`, `NEXT-ACTIONS.md`, `SESSION-LOG.md`) inside `docs/linux-headless/`.
- **Consequences & Trade-offs:** Zero conflicts with upstream `docs/` when rebasing/merging from `ClassicOldSong/Apollo`.

## ADR-006 — Keep `PROJECT_FQDN` as `dev.lizardbyte.app.Sunshine` for MVP
- **Date:** 2026-12-20
- **Status:** `Accepted`
- **Linked Ref:** `NFR-005`, `CMakeLists.txt:13`, `cmake/prep/special_package_configuration.cmake:15-38`
- **Context:** `CMakeLists.txt:13` defines `PROJECT_FQDN "dev.lizardbyte.app.Sunshine"`, and `cmake/prep/special_package_configuration.cmake:15-38` uses it directly as part of input filenames under `packaging/linux/`.
- **Options Considered:**
  1. Keep `dev.lizardbyte.app.Sunshine` — Zero upstream file renames, clean rebases, build works immediately.
  2. Rename to `com.amajinxlab.Apollo` — Clean fork identity, but requires renaming 5+ upstream files and creates rebase conflicts.
- **Decision:** Keep `PROJECT_FQDN` as `dev.lizardbyte.app.Sunshine` for MVP. For side-by-side coexistence with Sunshine in M4, use a separate `systemd --user` service name (e.g., `apollo-headless.service`) under `scripts/linux-headless/`.
- **Consequences & Trade-offs:** Default `.desktop`/tray metadata still uses Sunshine's ID; easy upstream sync preserved.

## ADR-007 — Use `sd-bus` (`libsystemd-dev`) Over `gio-2.0` for Mutter D-Bus Integration
- **Date:** 2026-12-20
- **Status:** `Accepted`
- **Linked Ref:** `FR-002`, `NFR-002`, `T-008`
- **Context:** The M3 `mutter_session_coordinator` (`virtual_display.{h,cpp}`) needs a D-Bus client library to talk to `org.gnome.Mutter.ScreenCast` (`CreateSession`, `RecordVirtual`, `PipeWireStreamAdded`, `Stop`).
- **Options Considered:**
  1. `gio-2.0` (`libglib2.0-dev`) — Familiar GLib event loop, but adds heavier GLib/GObject API boilerplate inside a C++ backend.
  2. `sd-bus` (`libsystemd-dev`, version `259.9-0ubuntu0.1` on Ubuntu 26.04) — Lightweight C API, built into the systemd stack, no GLib main loop required for D-Bus calls/signals.
- **Decision:** Choose `sd-bus` (`libsystemd-dev`) for the Mutter ScreenCast D-Bus controller in M3.
- **Consequences & Trade-offs:** Ties the Mutter controller to systemd-based Linux distros (acceptable since MVP targets Ubuntu 26.04 GNOME Wayland). `libsystemd` pkg-config module name is `libsystemd` (version `259`).

## ADR-008 — SHM-First PipeWire Capture for MVP; DMA-BUF Import Deferred
- **Date:** 2026-12-20
- **Status:** `Superseded by REV-016 / REV-021` (DMA-BUF zero-copy default with automatic SHM fallback)
- **Linked Ref:** `FR-003`, `FR-004`, `NFR-001`, `T-013a`
- **Context:** `pipewire_grab.cpp` requests `SPA_DATA_MemFd | SPA_DATA_MemPtr` (SHM) buffers and copies them into a packed staging buffer for `va_ram_t` encoding. Live `T-013` probes passed on the target PC with low capture CPU usage (`2.9%` at `1600×900`, `3.8%` at `1920×1080`). The architecture originally described DMA-BUF as the preferred zero-copy path with SHM fallback, but no DMA-BUF import path was implemented. Importing Mutter DMA-BUF modifiers across DRM devices into VAAPI adds cross-device/compatibility risk that is not required to deliver the headless MVP.
- **Options Considered:**
  1. Implement DMA-BUF import into VAAPI now + retain SHM fallback — best potential zero-copy performance, but larger scope, modifier/DRM-device compatibility risk, and needs additional hardware validation before `T-014`/`T-015`.
  2. Keep SHM (`MemFd`/`MemPtr`) as the supported MVP path; defer DMA-BUF zero-copy post-MVP — matches tested implementation, keeps hardening focused, preserves existing `va_ram_t` encode path.
- **Decision:** Option 2 — SHM-first capture is the supported MVP path. DMA-BUF zero-copy import is deferred post-MVP. Docs and acceptance criteria are updated to match implementation.
- **Consequences & Trade-offs:** Extra CPU copy per frame, acceptable on target hardware per `T-013` probes; needs end-to-end encode CPU measurement in `T-014`/`T-015`. Revisit DMA-BUF only after MVP QA if encode/capture load becomes a bottleneck.
