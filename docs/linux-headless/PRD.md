# Product Requirements Document (PRD) — AmajinXLab/Apollo Linux Headless

- **Project:** `AmajinXLab/Apollo` (fork of `ClassicOldSong/Apollo`, GPL-3.0)
- **Branch:** `feat/linux-headless`
- **Status:** Approved v1.0 (Gates **G0 / G1** passed after Codex review `F-1`–`F-7`)
- **Last Updated:** 2026-12-20

> Requirement status tags follow AIDF: `Confirmed` | `Proposed` | `Assumption` | `Unknown` | `Rejected`.

---

## 1. Discovery Summary (Gate G0)

### Problem Statement
- `ClassicOldSong/Apollo` is a popular Sunshine fork whose headline feature — built-in **Virtual Display** with automatic resolution/FPS matching via **SudoVDA** — is **Windows-only** (`Confirmed`).
- On Linux, Apollo can only capture **existing physical/compositor outputs** (`nvfbc`, `wlr`, `kms`, `x11`) and has no virtual display lifecycle (`Confirmed`, verified via source & Codex analysis).
- Goal: Enable **headless remote desktop (no physical monitor attached)** on Ubuntu Linux using Apollo + Moonlight/Artemis, stored in a reusable fork at **`AmajinXLab/Apollo`** so it can be installed on other PCs (`Confirmed`).

### Target Users & Roles
- **Self-Host Owner / Admin (`Confirmed`):** Installs, builds, configures, and maintains Apollo on one or more personal/lab Linux PCs (headless or desktop).
- **Remote Client User (`Confirmed`):** Connects from Moonlight/Artemis clients (phone, tablet, laptop) to use the Linux desktop remotely with client-matched resolution/framerate.

### Core Goals & Success Criteria
- Boot/run the Linux PC **without any physical monitor connected** and successfully connect via Moonlight/Artemis (`Confirmed`).
- Automatically create a virtual monitor when a stream starts and remove it cleanly when the stream ends (`Proposed`, modeled after Apollo's Windows UX).
- Use **Intel QuickSync / VAAPI** hardware encoding (`h264_vaapi` proven working on UHD 630) so CPU load stays low on modest hardware (`Confirmed`).
- Keep installation reproducible across other Linux PCs via script/docs/packaging in `AmajinXLab/Apollo` (`Confirmed`).

### Scope Boundaries
- **In Scope (MVP):**
  - Fork & clean branch workflow on `AmajinXLab/Apollo` (`feat/linux-headless`) (`Confirmed`).
  - GNOME Wayland headless virtual display via `org.gnome.Mutter.ScreenCast` (`RecordVirtual`) + PipeWire capture backend (`Proposed`, validated by Phase 0 PoC).
  - Variable-framerate PipeWire negotiation (`framerate=0/1`, `max-framerate`) (`Confirmed` from Phase 0 PoC).
  - Hardware H.264 encoding via VAAPI (`/dev/dri/renderD128`, `iHD`) (`Confirmed` from Phase 0 PoC).
  - Non-root input injection via `inputtino` + documented `udev` rule for `/dev/uinput` (`Proposed`).
  - `systemd --user` service template with linger enabled (`Proposed`).
  - Reusable setup script + Linux headless documentation (`Proposed`).
- **Out of Scope (Deferred / Post-MVP):**
  - HEVC/AV1 VAAPI encoding tuning (currently `hevc_vaapi` fails on default free `iHD` driver on CoffeeLake) (`Proposed`).
  - Pre-login GDM capture / multi-user switching (`Unknown` — requires separate testing).
  - Non-GNOME headless compositor backend (`sway`/`wlroots` or `gamescope`) (`Proposed` as Phase 3 portability option).
  - `VKMS + kmsgrab` primary backend (`Rejected` for GNOME 50 primary path; kept only as fallback experiment per `ADR-003`).
  - Full Flatpak/AppImage release automation & `.deb` CI matrix (`Proposed` post-MVP).
  - Clipboard sync overhaul & Linux `libei` migration (`Proposed` post-MVP).
  - DMA-BUF zero-copy PipeWire capture into VAAPI (`ADR-008` — SHM `MemFd`/`MemPtr` is the supported MVP path; DMA-BUF deferred post-MVP).

### Constraints & Assumptions
- Primary target PC: Ubuntu 26.04.1 LTS (`7.0.0-48-generic`), Intel Core i3-8100T (4 core), 7.5 GiB RAM, Intel UHD 630 (`i915`, `renderD128`), GNOME Shell 50.1 (Mutter 18), PipeWire 1.6.2 (`Confirmed`).
- Existing `gnome-remote-desktop 50.2` (RDP port `3389`) remains untouched as rescue access (`Confirmed`).
- Fork must comply with **GPL-3.0** (keep modifications open-source and preserve upstream attribution) (`Confirmed`).
- MVP desktop environment target: **GNOME Wayland only** (Ubuntu 24.04/26.04+); non-GNOME DEs deferred post-MVP (`Confirmed`).
- MVP video codec target: **H.264 VAAPI** (`/dev/dri/renderD128`, `iHD`); HEVC/HDR deferred post-MVP (`Confirmed`).
- Package/FQDN identity (`ADR-006`): keep `PROJECT_FQDN` as `dev.lizardbyte.app.Sunshine` for MVP (`Confirmed`).

---

## 2. Functional Requirements

| ID | Module | Requirement | Status | Acceptance Criteria |
| :--- | :--- | :--- | :--- | :--- |
| `FR-001` | Repo & Build | Forked Apollo builds cleanly on Ubuntu 26.04.1 LTS from `AmajinXLab/Apollo` branch `feat/linux-headless`. | `Confirmed` | CMake + Ninja build completes with 0 errors and produces runnable binary without modifying upstream `docs/`. |
| `FR-002` | Virtual Display | Create a single active virtual monitor on stream start and destroy it cleanly on stream stop/crash using GNOME Mutter `RecordVirtual`. | `Confirmed` | Calling stream start spawns a Mutter virtual output and emits PipeWire `node_id`; stopping stream closes session with 0 leftover monitors (disconnect/reconnect & crash cleanup verified). Multi-client behavior in MVP: single active virtual session (explicitly reject or log clearly when a second conflicting virtual session is requested). |
| `FR-003` | Capture Backend | Capture frames from PipeWire `node_id` via Apollo's `platf::display_t` contract, negotiating variable framerate (`0/1` + `max-framerate`) and target resolution (`embedded` cursor for MVP) over SHM buffers (`SPA_DATA_MemFd`/`MemPtr`, `ADR-008`). | `Confirmed` | Receives continuous `BGRx`/`BGRA` buffers matching negotiated client width/height without `no more input formats` error; clear error logged if negotiation fails or requested size is unsupported; incomplete/malformed buffers (short chunk, invalid stride, or out-of-range dimensions) are dropped without publishing partial frames. |
| `FR-004` | Video Encoding | Encode captured SHM frames using Intel VAAPI H.264 (`/dev/dri/renderD128`, `LIBVA_DRIVER_NAME=iHD`); DMA-BUF zero-copy import is deferred post-MVP (`ADR-008`). | `Confirmed` | Smooth H.264 stream delivered to Moonlight/Artemis with hardware encode active (low CPU usage). |
| `FR-005` | Input Injection | Mouse, keyboard, scroll, and touch/pen events work under non-root `systemd --user` service. | `Proposed` | With documented `udev` rule applied to `/dev/uinput`, client mouse/keyboard controls GNOME desktop normally. |
| `FR-006` | Headless Audio | Stream desktop audio cleanly through PipeWire/PulseAudio without requiring physical speakers/monitor audio. | `Proposed` | Audio is captured from PipeWire default sink `.monitor` (or virtual null sink) and heard on Moonlight/Artemis client. |
| `FR-007` | Reusability | Provide scripted provisioning and docs so another Ubuntu GNOME PC can reproduce the setup cleanly. | `Confirmed` | Fresh PC can follow `docs/linux-headless/` + setup script to install deps, apply udev rules, configure user service, and verify prerequisites. |

---

## 3. Core User Journeys

1. **First-time Install on a PC:** Clone `AmajinXLab/Apollo` → run prerequisite/setup script (deps, udev rule for `/dev/uinput`, `loginctl enable-linger`) → build/install → enable `systemd --user` service → pair Moonlight/Artemis client via Web UI.
2. **Normal Headless Stream:** PC boots with no physical monitor → user starts Desktop app from Moonlight/Artemis → Apollo opens Mutter `RecordVirtual` session → PipeWire negotiates client resolution & `max-framerate` → VAAPI encodes H.264 → user works on desktop with mouse/keyboard/audio.
3. **Disconnect / Clean Shutdown:** Client disconnects or quits app → Apollo stops PipeWire capture & calls Mutter `Session.Stop()` → virtual monitor removed cleanly.
4. **Failure / Recovery:** If Mutter D-Bus is unavailable (e.g., non-GNOME DE or pre-login), Apollo logs a clear actionable error and fails the headless virtual-display request cleanly (**does not** silently pretend `kms`/`x11` provides a virtual monitor). Existing `wlr`/`kms`/`x11` capture backends remain selectable explicitly when a real output already exists. On target PC #1, `gnome-remote-desktop` (port `3389`) remains available as rescue access.

---

## 4. Non-Functional Requirements (NFR)

| ID | Category | Target / Requirement | Status |
| :--- | :--- | :--- | :--- |
| `NFR-001` | Performance | Use hardware `h264_vaapi` encoding on Intel UHD 630; target low latency and avoid saturating 4-core i3-8100T CPU (measure CPU % during 1080p60/720p60 test). | `Proposed` |
| `NFR-002` | Security & Least Privilege | Run Apollo as a non-root `systemd --user` service; do **not** require `CAP_SYS_ADMIN` for the Mutter/PipeWire path; scope `/dev/uinput` access via `udev` rule (`GROUP="input"` or `TAG+="uaccess"`). Never commit tokens/certs. | `Proposed` |
| `NFR-003` | Maintainability | Keep upstream `master` and upstream `docs/` untouched; isolate fork documentation in `docs/linux-headless/` and changes behind clean `#ifdef` / Linux backend modules to minimize rebase conflicts with `ClassicOldSong/Apollo`. | `Confirmed` |
| `NFR-004` | License Compliance | Maintain `GPL-3.0` compliance, original copyrights, and public source availability on `AmajinXLab/Apollo`. | `Confirmed` |
| `NFR-005` | Identity / Coexistence | Define fork package/service metadata clearly so `AmajinXLab/Apollo` does not unexpectedly overwrite an existing Sunshine install (`CMakeLists.txt:13`). | `Proposed` |

---

## 5. Open Questions (Resolved for MVP)

1. **DE scope (`Confirmed`):** **GNOME Wayland only** for MVP (non-GNOME deferred post-MVP).
2. **Codec scope (`Confirmed`):** **H.264 VAAPI** for MVP (HEVC/HDR deferred post-MVP).
3. **`PROJECT_FQDN` (`Confirmed`, `ADR-006`):** Keep `dev.lizardbyte.app.Sunshine` for MVP to avoid renaming upstream packaging files and minimize rebase conflicts.
