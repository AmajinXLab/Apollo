# System Architecture — AmajinXLab/Apollo Linux Headless

- **Status:** Approved v1.0 (Gate **G3** passed after Codex review `F-1`–`F-7`)
- **Last Updated:** 2026-12-20
- **Basis:** Verified source inspection + Codex read-only analysis + Phase 0 live PoC on Ubuntu 26.04.1 / GNOME Shell 50.1

---

## 1. Tech Stack & Verified Baseline

| Layer | Choice | Status / Evidence | Rejected Alternatives |
| :--- | :--- | :--- | :--- |
| **Core Host** | `AmajinXLab/Apollo` (C++, CMake/Ninja, GPL-3.0) | Forked from `ClassicOldSong/Apollo` @ `adc5c5a0` | Vanilla Sunshine (lacks Apollo permission system & virtual-display UX) |
| **Virtual Display** | GNOME `org.gnome.Mutter.ScreenCast` (`Version = 4`, `RecordVirtual`) | **Verified in Phase 0 PoC** (`poc_mutter_virtual.py`) | `VKMS` (multi-DRM device / Mutter adoption / cross-device DMA-BUF risk — see `ADR-003`) |
| **Video Capture** | **PipeWire 1.6.2** (`libpipewire-0.3`) | **Verified in Phase 0 PoC:** 10/10 `BGRx` frames received (`1280×720`, `framerate=0/1`, `max-framerate=60/1`, DMA-BUF modifiers + SHM). **Live MVP backend:** SHM (`MemFd`/`MemPtr`) staged copy for `va_ram_t` (`ADR-008`); DMA-BUF zero-copy deferred post-MVP. | `wlgrab` (requires `zwlr_screencopy_manager_v1`, unsupported by GNOME Mutter); `kmsgrab` (needs `CAP_SYS_ADMIN` & active DRM scanout) |
| **Video Encode** | **Intel VAAPI (`iHD_drv_video.so`, `/dev/dri/renderD128`) — H.264** | **Verified in Phase 0 PoC:** `h264_vaapi` 1280×720@60 OK | `hevc_vaapi` (currently fails on default free `iHD` driver: `No usable encoding entrypoint found`) |
| **Audio Capture** | PipeWire (`PulseAudio on PipeWire 1.6.2`, libpulse API) | **Verified (T-014b):** host default sink `.monitor` and `sink-sunshine-stereo.monitor` tone capture (`peak=0.250`, `rms=0.173` both channels); virtual null-sink create/select/restore PASS; `is_sink_available()` detects host/virtual sinks and rejects missing/empty names | — |
| **Input Injection** | Existing `inputtino` (`src/platform/linux/input/inputtino.cpp`) + `udev` rule for `/dev/uinput` | Existing in Apollo; needs udev rule (`/dev/uinput` is currently `crw------- root:root`) | `libei` migration (deferred post-MVP to keep scope focused) |
| **Service Model** | `systemd --user` service (`Linger=yes`) | **Verified** `XDG_RUNTIME_DIR=/run/user/1000` & session D-Bus active | System daemon (lacks user Wayland socket & session D-Bus needed for Mutter) |

---

## 2. System Topology & Data Flow

```mermaid
flowchart LR
    Client["Moonlight / Artemis Client"] -->|RTSP + Resolution/FPS| Core["Apollo Core (src/process.cpp, src/nvhttp.cpp)"]
    Core -->|Virtual Display Lifecycle| VDisp["Linux Virtual Display Provider (Mutter D-Bus)"]
    VDisp -->|CreateSession / RecordVirtual / Stop| Mutter["GNOME Shell 50.1 / Mutter 18"]
    Mutter -->|PipeWireStreamAdded node_id| PW["PipeWire Capture Backend (libpipewire-0.3)"]
    Mutter -->|BGRx/BGRA Frames (SHM MemFd/MemPtr, VFR 0/1)| PW
    PW -->|Convert / Import Frame| VA["Intel VAAPI Encode (h264_vaapi, renderD128)"]
    VA -->|H.264 RTP Stream| Client
    Audio["PipeWire Audio Monitor Sink"] -->|Opus Audio Stream| Client
    Client -->|Mouse / Keyboard / Gamepad| Input["inputtino (/dev/uinput via udev rule)"]
    Input --> Mutter
```

---

## 3. Verified Codebase Seams in Apollo

All paths below were verified directly in the cloned repository (`adc5c5a0`):

| Area | File & Lines | Current State | Planned Linux Extension |
| :--- | :--- | :--- | :--- |
| **Core Virtual Display Seam** | `src/process.h:34,93-94,111`, `src/process.cpp:239-341,759-804`, `src/main.cpp:28,373`, `src/nvhttp.cpp:43,462` | Guarded for Windows `VDISPLAY` (`src/platform/windows/virtual_display.h`) | Introduce a thin platform-neutral virtual-display lifecycle interface (or Linux counterpart in `src/platform/linux/virtual_display.{h,cpp}`) wired to session start/stop & client-requested resolution/FPS |
| **Shared Display Config** | `src/display_device.cpp:24-27,306-342,783-784` | Parses client mode config; Windows headers under `#ifdef _WIN32` | Reuse parsed width/height/FPS parameters to drive Mutter virtual stream negotiation |
| **Linux Capture Registry** | `src/platform/linux/misc.cpp:921-1040` | Selects among `nvfbc`, `wlr`, `kms`, `x11` | Add optional `pipewire` / `mutter` capture source guarded by `SUNSHINE_BUILD_PIPEWIRE` (or similar CMake flag) |
| **Linux Input** | `src/platform/linux/input/inputtino.cpp:24-120` | Delegates to `inputtino`; line `:114` has `// TODO: if has_uinput` | Keep `inputtino`; add clear runtime check/log for `/dev/uinput` accessibility + ship `udev` rule & docs |
| **Build & Identity** | `CMakeLists.txt:13` (`PROJECT_FQDN "dev.lizardbyte.app.Sunshine"`), `cmake/dependencies/linux.cmake` (currently empty), `packaging/linux/sunshine.service.in` | Uses Sunshine FQDN and lacks PipeWire/D-Bus discovery | Keep `PROJECT_FQDN` (`ADR-006`). Add optional `libpipewire-0.3` + D-Bus (`sd-bus` vs `gio-2.0` finalized in `T-008`) CMake discovery guarded by `SUNSHINE_BUILD_PIPEWIRE` |

---

## 4. Integration Contract & Lifecycle (Added per Codex `F-1`–`F-4`)

### 4.1 Apollo `platf::display_t` Contract & Session Coordinator (`F-1`)
- `src/video.cpp:1148-1336` owns a `platf::display_t` instance, calls `capture(...)` in a loop, manages image allocation/reuse (`dummy_img`), and feeds frames to the encoder (`VAAPI` expects `/dev/dri/renderD128` DRM device setup per `src/platform/linux/vaapi.cpp:518-550`).
- Because `node_id` from Mutter is **per-session** while `src/platform/linux/misc.cpp:921-981` registers capture sources globally, a lightweight **`mutter_session_coordinator`** (in `virtual_display.{h,cpp}`) owns the active Mutter D-Bus session and exposes the active `node_id` + geometry to the PipeWire `display_t` implementation (`pipewire_grab.cpp`).
- On `display_t::capture(...)` reinit or stream stop, `pipewire_grab.cpp` disconnects from the PipeWire stream cleanly **before** the coordinator invokes `Session.Stop()` on Mutter.

### 4.2 Three Separate Resolution Layers (`F-2`) — Empirically Verified (`T-011`)
Do **not** conflate these three steps, though Mutter 18 couples (1) and (2) automatically once connected:
1. **Virtual monitor logical size (Mutter):** Empirically verified on GNOME Shell 50.1 (Mutter 18) — negotiating PipeWire caps `width × height` automatically sizes `Meta-0` to the exact requested logical mode (`1280×720@60`, `1600×900@60`, `1920×1080@60`). No separate `DisplayConfig.ApplyMonitorsConfig` resize call is needed for initial sizing.
2. **PipeWire stream format negotiation:** Negotiate `BGRx`/`BGRA`, `framerate=0/1` + `max-framerate`, and requested `width × height` (fall back cleanly with explicit log if exact size/modifier fails).
3. **Apollo encoder output dimensions:** Match negotiated buffer dimensions (`vaapi` `h264_vaapi`), scaling or failing explicitly rather than silently cropping.
- **Side effect observed with physical monitor attached:** While `Meta-0` (`60 Hz`) was active alongside `DP-1`, Mutter dropped `DP-1` from `180.0 Hz` to `60.0 Hz`, then restored `DP-1` to `180.0 Hz` upon `Session.Stop()`.

### 4.3 Cursor Mode & Pointer Coordinate Mapping (`F-3`)
- **MVP cursor mode:** **`embedded`** (`cursor-mode = 1` in Mutter `RecordVirtual`, so Mutter renders the cursor into the frame). Verified working in `T-011` (`8/8` buffers at `1600×900` and `1920×1080`). `metadata` cursor mode is deferred post-MVP.
- **Coordinate mapping (verified T-014a):** `Meta-0` is placed at logical `(1920, 0)` while `DP-1` occupies `(0, 0)` `1920×1080`; the backend queries this geometry from Mutter `DisplayConfig` and populates `platf::display_t` `offset_x/offset_y/env_width/env_height`. `inputtino` absolute pointer events add the virtual-monitor offset and scale against the full desktop extents (`touch_port_t`: `offset_x/offset_y/width=env_width/height=env_height`). Live validation at `1280×720` (`3200×1080`), `1024×768` (`2944×1080`), and `1600×900` (`3520×1080`) confirmed requested local targets match the embedded cursor position (`18×22 px` bbox). `/dev/uinput` writability gates the `pen_touch` capability with an actionable remediation log.

### 4.4 Ownership, Concurrency & Crash Cleanup (`F-4`)
- **MVP concurrency:** **Single active virtual session** (explicitly log/reject a second simultaneous virtual-display creation request rather than silently colliding).
- **Teardown order:** (1) Stop Apollo capture loop & disconnect PipeWire stream → (2) Call Mutter `Session.Stop()` → (3) Clear active `node_id` and geometry.
- **Empirically verified (`T-011`):**
  - Repeated disconnect/reconnect (2 consecutive cycles): **PASS** (`5/5` frames each, clean `Meta-0` removal and `DP-1` restore to `180 Hz`).
  - Apollo **`SIGKILL` crash** (no `Session.Stop()`): **PASS** — Mutter automatically destroyed `Meta-0` and removed PipeWire node `75` within `1.5s` on D-Bus peer disconnect.
  - `gnome-remote-desktop` coexistence: **PASS** (`active`, `enabled`, port `3389` unaffected; pre-existing node `94` untouched).
  - **Still pending manual verification:** Lock-screen behavior, physical-monitor-unplugged boot/stream, and Mutter/session restart.

### 4.5 Planned New / Modified Files (Minimal Footprint)

```text
src/platform/linux/
├── virtual_display.h        # (New) Linux virtual display coordinator interface
├── virtual_display.cpp      # (New) Mutter ScreenCast D-Bus controller (CreateSession / RecordVirtual / Stop)
├── pipewire_frame.h         # (New) Pure layout validation + complete-frame copy helper
├── pipewire_grab.cpp        # (New) platf::display_t subclass for PipeWire (VFR 0/1 + max-framerate, BGRx/BGRA, embedded cursor)
├── misc.cpp                 # (Edit) Register pipewire/mutter source alongside existing backends
└── input/inputtino.cpp      # (Edit, small) Improve /dev/uinput accessibility warning/capability check

scripts/linux-headless/
├── install-deps-ubuntu.sh       # (New) Provision build & runtime packages for Ubuntu 26.04 (24.04 marked untested until verified)
├── 60-apollo-uinput.rules       # (New) Scoped udev rule (prefix 60- required so TAG+="uaccess" runs before 73-seat-late.rules)
├── setup-device-permissions.sh  # (New) Install udev rule, modules-load config, input/render group membership
└── setup-user-service.sh        # (Implemented T-015) Install systemd --user unit (apollo-headless.service) & verify linger/uinput/renderD128/Mutter/PipeWire
```

*(Exact filenames may be refined during implementation if Apollo's CMake target layout benefits from a cleaner split.)*

### 4.6 User Service & Deployment Model (`T-015`, Verified)

- **Build/install:** `cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release -DSUNSHINE_ENABLE_CUDA=OFF -DCMAKE_POLICY_VERSION_MINIMUM=3.5` then `cmake --build build` and `sudo cmake --install build`. The binary compiles `SUNSHINE_ASSETS_DIR` at configure time (`/usr/local/assets` for default prefix), so `assets/web/index.html` and `assets/shaders/opengl/` must exist at the matching prefix. For coexistence with an existing Sunshine package, configure a distinct `CMAKE_INSTALL_PREFIX` (e.g. `/opt/apollo-headless`) and pass `--prefix` to `setup-user-service.sh`.
- **Unit name & isolation:** `apollo-headless.service` only; never writes/overwrites `sunshine.service`. `PROJECT_FQDN` remains `dev.lizardbyte.app.Sunshine` (`ADR-006`).
- **systemd --user unit:** `WantedBy=gnome-session.target`, `PartOf=gnome-session.target`, `After=gnome-session.target graphical-session.target pipewire.service pipewire-pulse.service`, `Wants=pipewire.service pipewire-pulse.service`, `Type=simple`, `ExecStartPre=/usr/bin/timeout 30s /bin/sh -c 'until busctl --user list | grep -q org.gnome.Mutter.ScreenCast; do sleep 1; done'`, `Restart=on-failure`, `RestartSec=5s`.
- **Prerequisite checks in script:** `Linger=yes` for target user (enables if needed), non-root read/write on `/dev/uinput` and `/dev/dri/renderD128`, `org.gnome.Mutter.ScreenCast` on user bus, active `pipewire.service` + `pipewire-pulse.service`, unit enabled. `--dry-run`, `--start`, `--uninstall`, `--prefix`, `--binary`, `--assets-dir` supported.
- **Live validation:** service active/enabled; `MainPID` runs `/usr/local/bin/sunshine`; ports `47984/47989/47990/48010` listening; `gnome-remote-desktop` stays active on `3389`; Web UI `GET /` → `307 /welcome`, `GET /welcome` → `200`; clean stop/uninstall removes process and leaves no `Meta-*` output.
- **Startup caveat:** `Linger=yes` keeps the user manager alive but does not create a GNOME session; because the unit is bound to `gnome-session.target`, it starts automatically after GNOME login. Target host enables GDM automatic login (`AutomaticLoginEnable=true`). GDM pre-login screen behavior remains an explicitly manual test (`T-011`/QA checklist).
- **Known non-blocker:** `Gamepad ds5` may log `Permission denied` for `/dev/uhid` before a fresh login applies supplementary `input`/`render` group membership; does not affect mouse/keyboard/audio MVP.

---

## 5. Key Technical Gotchas (Empirically Verified)

1. **Variable Framerate (`framerate=0/1`):** Mutter `RecordVirtual` advertises `framerate=0/1` and `max-framerate=60/1`. Forcing a fixed `framerate=30/1` fails with `no more input formats`. The PipeWire backend **must** negotiate variable framerate.
2. **SHM vs DMA-BUF Path (`ADR-008`):** Phase 0 showed Mutter offers both `DMA-BUF` (with modifiers) and `SHM` buffers (`BGRx`/`BGRA`). MVP supports **SHM (`SPA_DATA_MemFd`/`MemPtr`) only**, copied into a packed staging buffer for `va_ram_t` encode; DMA-BUF zero-copy import is deferred post-MVP. Incomplete, short, or invalid-stride buffers are rejected without advancing `staging_seq_`/timestamp, so Apollo never publishes mixed old/new pixels. Dimensions are bounded (`≤16384 px` per axis, `≤512 MiB` packed frame, fps `≤1000`) to avoid overflow/excess allocation.
3. **Clean Teardown:** If Apollo exits abruptly or a stream stops, Mutter's `Session.Stop()` must be called (or rely on D-Bus disconnect cleanup) so no orphan virtual monitors remain.
4. **Lock Screen & Pre-Login:** Behavior of `RecordVirtual` while GNOME screen is locked or at GDM login has **not yet been verified** (`T-011`). `apollo-headless.service` is bound to `gnome-session.target` and the target PC uses GDM auto-login; `Linger=yes` alone does not create a GNOME session at the login screen. Keep `gnome-remote-desktop` (port `3389`) active on target PC #1 during testing.
5. **Embedded Cursor & Cursor-Only Chunks:** With `cursor-mode=1` (embedded cursor), Mutter 50.1 emits cursor-only updates as zero-sized chunks flagged `SPA_CHUNK_FLAG_CORRUPTED` (`size=0`). `pipewire_grab.cpp` treats these as no-ops; the cursor is painted into full frames (forced cursor overlay) triggered by actual UI damage. Absolute pointer mapping was validated against those full frames (`T-014a`).
6. **Audio Capture & Sink Switching:** Linux audio uses libpulse against PipeWire (`pipewire-pulse`). `sink_info()` creates `sink-sunshine-stereo/-surround51/-surround71` null sinks for virtual audio; `microphone()` records `<sink>.monitor`; `set_sink()` switches/default-restores the default sink; `is_sink_available()` validates sink existence before releasing/restoring contexts so unavailable sinks trigger retry rather than hanging cleanup.

---

## 6. Security, Permissions & Coexistence Policy

- **Service runs as non-root user (`systemd --user`, e.g., `apollo-headless.service`).**
- **No `CAP_SYS_ADMIN`** required for the Mutter/PipeWire backend.
- **Device permissions (verified `T-010`, `T-015`):**
  - `/dev/uinput`: scoped access (`GROUP="input"` or `TAG+="uaccess"`, mode `0660`), never world-writable `0666`.
  - `/dev/dri/renderD128`: verify non-root service user has `render` / seat ACL access for `h264_vaapi` (`src/platform/linux/vaapi.cpp:518-550`).
- **Session startup & coexistence (`F-5`, verified `T-015`):** `apollo-headless.service` starts after GNOME session login with usable user D-Bus/PipeWire state (`gnome-session.target` active; `Linger=yes` alone does not guarantee a GNOME session). `gnome-remote-desktop` (RDP port `3389`) remains active and unaffected; Apollo uses GameStream ports `47984/47989/47990/48010`. Details in `HEADLESS-GUIDE.md` and `QA-REPORT.md`.
- Never commit TLS certs, pairing keys, passwords, or `.env` files to `AmajinXLab/Apollo`.
