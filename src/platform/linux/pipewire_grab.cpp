/**
 * @file src/platform/linux/pipewire_grab.cpp
 * @brief PipeWire capture backend for GNOME Mutter ScreenCast displays (ADR-003, REV-009, REV-016..REV-019).
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cmath>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <fcntl.h>
#include <limits>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <unistd.h>
#include <vector>

#include <drm_fourcc.h>
#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/raw-utils.h>
#include <spa/pod/builder.h>
#include <spa/pod/iter.h>
#include <spa/utils/result.h>

#ifdef SUNSHINE_BUILD_VAAPI
  #include "graphics.h"
#endif
#include "pipewire_frame.h"
#include "src/logging.h"
#include "src/platform/common.h"
#include "src/utility.h"
#include "src/video.h"
#include "vaapi.h"
#include "virtual_display.h"

using namespace std::literals;

namespace platf {
  namespace {
    constexpr auto kDmabufNegotiationTimeout = std::chrono::seconds(3);
    constexpr auto kShmNegotiationTimeout = std::chrono::seconds(5);
    constexpr auto kFrameWaitTimeout = std::chrono::milliseconds(200);
    constexpr std::string_view kProbeDisplayName = "mutter-pw:probe";

    void ensure_pw_init() {
      static std::once_flag init_flag;
      std::call_once(init_flag, []() {
        pw_init(nullptr, nullptr);
      });
    }

    bool parse_node_id(std::string_view display_name, uint32_t &out_node_id) {
      if (!display_name.starts_with(mutter_vdisplay::display_name_prefix)) {
        return false;
      }
      auto suffix = display_name.substr(mutter_vdisplay::display_name_prefix.size());
      if (suffix.empty() || suffix == "probe"sv) {
        return false;
      }
      uint64_t val = 0;
      for (char ch : suffix) {
        if (ch < '0' || ch > '9') {
          return false;
        }
        val = val * 10 + static_cast<uint64_t>(ch - '0');
        if (val > UINT32_MAX) {
          return false;
        }
      }
      if (val == 0) {
        return false;
      }
      out_node_id = static_cast<uint32_t>(val);
      return true;
    }

    uint32_t spa_format_to_drm_fourcc(uint32_t spa_format) {
      switch (spa_format) {
        case SPA_VIDEO_FORMAT_BGRx:
          return DRM_FORMAT_XRGB8888;
        case SPA_VIDEO_FORMAT_BGRA:
          return DRM_FORMAT_ARGB8888;
        default:
          return 0;
      }
    }

    bool extract_offered_modifiers(const spa_pod_prop *mod_prop, std::vector<uint64_t> &out_mods) {
      out_mods.clear();
      if (!mod_prop) {
        return false;
      }
      uint32_t n_vals = 0;
      uint32_t choice = SPA_CHOICE_None;
      const spa_pod *vals = spa_pod_get_values(&mod_prop->value, &n_vals, &choice);
      if (!vals || vals->type != SPA_TYPE_Long || n_vals == 0) {
        return false;
      }
      const auto *arr = static_cast<const int64_t *>(SPA_POD_BODY(vals));
      if (choice == SPA_CHOICE_None || n_vals == 1) {
        out_mods.push_back(static_cast<uint64_t>(arr[0]));
        return true;
      }
      if (choice == SPA_CHOICE_Enum) {
        // Element 0 is the default; elements 1..n_vals-1 are the enum alternatives.
        for (uint32_t i = 1; i < n_vals; ++i) {
          out_mods.push_back(static_cast<uint64_t>(arr[i]));
        }
        if (out_mods.empty()) {
          out_mods.push_back(static_cast<uint64_t>(arr[0]));
        }
        return true;
      }
      for (uint32_t i = 0; i < n_vals; ++i) {
        out_mods.push_back(static_cast<uint64_t>(arr[i]));
      }
      return !out_mods.empty();
    }

    uint64_t choose_preferred_modifier(const std::vector<uint64_t> &offered) {
      // Prefer Intel tiled formats (Y then X) or linear; skip compressed CCS modifiers
      // to keep EGL/VAAPI import reliable on Intel Coffee Lake (Gen9.5).
      constexpr std::array<uint64_t, 3> kPriority {
        I915_FORMAT_MOD_Y_TILED,
        I915_FORMAT_MOD_X_TILED,
        DRM_FORMAT_MOD_LINEAR,
      };
      for (uint64_t pref : kPriority) {
        if (std::find(offered.begin(), offered.end(), pref) != offered.end()) {
          return pref;
        }
      }
      for (uint64_t mod : offered) {
        if (mod != DRM_FORMAT_MOD_INVALID) {
          return mod;
        }
      }
      return DRM_FORMAT_MOD_LINEAR;
    }

    struct pw_shm_img_t: public img_t {
      std::vector<uint8_t> storage;

      ~pw_shm_img_t() override {
        data = nullptr;
      }
    };

    class pw_display_t: public display_t, public std::enable_shared_from_this<pw_display_t> {
    public:
      struct pw_buffer_lease_t {
        std::weak_ptr<pw_display_t> owner;
        std::shared_ptr<std::atomic<int64_t>> active_leases;
        pw_buffer *buf = nullptr;

        ~pw_buffer_lease_t() {
          if (active_leases) {
            active_leases->fetch_sub(1, std::memory_order_relaxed);
          }
          if (buf) {
            if (auto disp = owner.lock()) {
              disp->requeue_buffer(buf);
            }
          }
        }
      };

#ifdef SUNSHINE_BUILD_VAAPI
      struct pw_dmabuf_img_t: public egl::img_descriptor_t {
        std::shared_ptr<pw_buffer_lease_t> lease;
      };
#endif

      ~pw_display_t() override {
        teardown_pipewire();
      }

      int init(mem_type_e hwdevice_type, const std::string &display_name, const ::video::config_t &config) {
        ensure_pw_init();

        mem_type = hwdevice_type;
        const int cfg_fps = config.framerate > 0 ? config.framerate : 60;
        delay = std::chrono::nanoseconds {1s} / cfg_fps;

        auto active = mutter_vdisplay::active_session();
        uint32_t parsed_node = 0;
        const bool has_parsed_node = parse_node_id(display_name, parsed_node);

        if (display_name == kProbeDisplayName || (!has_parsed_node && !active)) {
          probe_only_ = true;
          use_dmabuf_ = false;
          width = 1920;
          height = 1080;
          env_width = width;
          env_height = height;
          offset_x = 0;
          offset_y = 0;
          BOOST_LOG(debug) << "Mutter PipeWire initialized in probe-only mode ("sv << width << 'x' << height << ')';
          return 0;
        }

        if (has_parsed_node) {
          node_id_ = parsed_node;
        } else if (active) {
          node_id_ = active->node_id;
        }

        uint32_t req_w = 1920;
        uint32_t req_h = 1080;
        uint32_t req_fps = static_cast<uint32_t>(cfg_fps);
        if (active) {
          if (active->width > 0 && active->height > 0) {
            req_w = active->width;
            req_h = active->height;
          }
          if (active->fps > 0) {
            req_fps = active->fps;
          }
        }
        // Ensure even dimensions for YUV420 / VAAPI encoding.
        req_w = std::max<uint32_t>(2, req_w & ~1u);
        req_h = std::max<uint32_t>(2, req_h & ~1u);
        req_fps = std::max<uint32_t>(1, req_fps);

        size_t layout_stride = 0;
        size_t layout_bytes = 0;
        if (req_fps > 1000 || !mutter_pw_frame::compute_layout(req_w, req_h, layout_stride, layout_bytes)) {
          BOOST_LOG(error) << "Unsupported Mutter virtual display request "sv << req_w << 'x' << req_h << '@' << req_fps
                           << "Hz (max dimension "sv << mutter_pw_frame::max_dimension
                           << "px, max frame "sv << (mutter_pw_frame::max_frame_bytes >> 20) << "MiB)"sv;
          return -1;
        }

        req_w_ = req_w;
        req_h_ = req_h;
        req_fps_ = req_fps;
        is_physical_ = active && active->kind == mutter_vdisplay::session_kind_e::physical_monitor;

        width = static_cast<int>(req_w);
        height = static_cast<int>(req_h);
        env_width = width;
        env_height = height;
        offset_x = 0;
        offset_y = 0;

        bool connected = false;
#ifdef SUNSHINE_BUILD_VAAPI
        if (mem_type == mem_type_e::vaapi) {
          if (mutter_vdisplay::is_shm_fallback_requested()) {
            BOOST_LOG(warning) << "Mutter PipeWire session flagged for SHM fallback; initializing SHM capture directly"sv;
          } else {
            connected = init_stream_attempt(true, req_w, req_h, req_fps, is_physical_);
            if (!connected) {
              BOOST_LOG(warning) << "PipeWire DMA-BUF negotiation failed on node "sv << node_id_
                                 << "; falling back automatically to SHM capture"sv;
              reset_stream_state();
            }
          }
        }
#endif
        if (!connected) {
          if (!init_stream_attempt(false, req_w, req_h, req_fps, is_physical_)) {
            return -1;
          }
        }

        // Snapshot negotiated fields under mutex_ before querying Mutter DisplayConfig (REV-012).
        int neg_w = 0;
        int neg_h = 0;
        bool dmabuf_active = false;
        uint64_t mod_active = DRM_FORMAT_MOD_INVALID;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          neg_w = width;
          neg_h = height;
          dmabuf_active = use_dmabuf_;
          mod_active = negotiated_modifier_;
        }

        // Resolve monitor placement relative to all logical monitors.
        std::optional<mutter_vdisplay::display_geometry_t> geometry;
        if (is_physical_) {
          geometry = mutter_vdisplay::query_monitor_geometry(active->connector);
        } else {
          for (int attempt = 0; attempt < 20; ++attempt) {
            geometry = mutter_vdisplay::query_virtual_display_geometry(static_cast<uint32_t>(neg_w), static_cast<uint32_t>(neg_h));
            if (geometry) {
              break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
          }
        }
        if (geometry) {
          // Align Mutter logical coordinates into capture pixel space so HiDPI fractional
          // scaling and mixed-DPI multi-monitor setups map mouse/touch/pen accurately (REV-013).
          const double scale_x = geometry->logical_width > 0
            ? static_cast<double>(neg_w) / static_cast<double>(geometry->logical_width)
            : (geometry->scale > 0.0 ? geometry->scale : 1.0);
          const double scale_y = geometry->logical_height > 0
            ? static_cast<double>(neg_h) / static_cast<double>(geometry->logical_height)
            : (geometry->scale > 0.0 ? geometry->scale : 1.0);
          offset_x = static_cast<int>(std::lround(geometry->offset_x * scale_x));
          offset_y = static_cast<int>(std::lround(geometry->offset_y * scale_y));
          env_width = std::max(neg_w, static_cast<int>(std::lround(geometry->env_width * scale_x)));
          env_height = std::max(neg_h, static_cast<int>(std::lround(geometry->env_height * scale_y)));
          if (is_physical_) {
            BOOST_LOG(info) << "Mutter physical monitor "sv << active->connector << " placed at "sv << offset_x << ',' << offset_y
                            << " in desktop "sv << env_width << 'x' << env_height
                            << " (scale="sv << geometry->scale << ')';
          } else {
            BOOST_LOG(info) << "Mutter virtual monitor placed at "sv << offset_x << ',' << offset_y
                            << " in desktop "sv << env_width << 'x' << env_height
                            << " (scale="sv << geometry->scale << ')';
          }
        } else {
          offset_x = 0;
          offset_y = 0;
          env_width = neg_w;
          env_height = neg_h;
          BOOST_LOG(warning) << "Could not query Mutter monitor geometry; assuming origin placement "sv
                             << neg_w << 'x' << neg_h;
        }

        if (dmabuf_active) {
          BOOST_LOG(info) << "PipeWire capture ready on node "sv << node_id_
                          << " ("sv << neg_w << 'x' << neg_h << ", VFR max "sv << req_fps
                          << "Hz, mode=DMA-BUF, modifier=0x"sv << std::hex << mod_active << std::dec << ')';
        } else {
          BOOST_LOG(info) << "PipeWire capture ready on node "sv << node_id_
                          << " ("sv << neg_w << 'x' << neg_h << ", VFR max "sv << req_fps << "Hz, mode=SHM)"sv;
        }
        return 0;
      }

      capture_e capture(const push_captured_image_cb_t &push_captured_image_cb, const pull_free_image_cb_t &pull_free_image_cb, bool * /*cursor*/) override {
        if (probe_only_) {
          BOOST_LOG(error) << "No active Mutter virtual display session; enable headless_mode or start the Virtual Display app"sv;
          return capture_e::error;
        }

        std::weak_ptr<pw_display_t> weak_self = weak_from_this();
        const uint64_t cb_token = mutter_vdisplay::set_pre_stop_callback([weak_self]() {
          auto self = weak_self.lock();
          if (!self) {
            return;
          }
          {
            std::lock_guard<std::mutex> lock(self->mutex_);
            self->stop_requested_ = true;
          }
          self->cv_.notify_all();
          self->teardown_pipewire();
        });
        auto clear_cb = util::fail_guard([cb_token]() {
          mutter_vdisplay::clear_pre_stop_callback(cb_token);
        });

        uint64_t last_seq = 0;
        auto telem_start = std::chrono::steady_clock::now();
        auto last_push_ts = std::chrono::steady_clock::time_point {};
        uint64_t telem_pushed = 0;
        double telem_max_gap_ms = 0.0;

        while (true) {
          std::shared_ptr<img_t> img_out;
          std::chrono::steady_clock::time_point frame_ts;
          bool has_frame = false;
          bool is_dmabuf = false;

          {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, kFrameWaitTimeout, [this, last_seq]() {
              return (use_dmabuf_ ? (dmabuf_staged_seq_ != last_seq && dmabuf_staged_buf_ != nullptr) : (front_seq_ != last_seq && !front_buf_.empty())) ||
                     stop_requested_ || stream_error_ || stream_ended_ || reinit_requested_;
            });

            if (reinit_requested_) {
              return capture_e::reinit;
            }
            if (stop_requested_ || stream_ended_) {
              return capture_e::ok;
            }
            if (stream_error_) {
              BOOST_LOG(error) << "PipeWire capture stream error: "sv
                               << (stream_error_msg_.empty() ? "unknown error" : stream_error_msg_);
              return capture_e::error;
            }
            is_dmabuf = use_dmabuf_;
            if (is_dmabuf) {
              has_frame = (dmabuf_staged_seq_ != last_seq && dmabuf_staged_buf_ != nullptr);
            } else {
              has_frame = (front_seq_ != last_seq && !front_buf_.empty());
            }
          }

          if (is_dmabuf && mutter_vdisplay::is_shm_fallback_requested()) {
            BOOST_LOG(warning) << "Triggering PipeWire reinit into SHM fallback after DMA-BUF import failure"sv;
            return capture_e::reinit;
          }

          if (!has_frame) {
            // Static VFR desktop: let Apollo check shutdown state cleanly.
            if (!push_captured_image_cb(nullptr, false)) {
              return capture_e::ok;
            }
            continue;
          }

          if (!pull_free_image_cb(img_out)) {
            return capture_e::interrupted;
          }

          bool got_frame = false;
#ifdef SUNSHINE_BUILD_VAAPI
          if (is_dmabuf) {
            auto *dimg = static_cast<pw_dmabuf_img_t *>(img_out.get());
            // Return any previously leased buffer held by this pool slot before grabbing the newest frame.
            dimg->lease.reset();
            dimg->reset();

            pw_buffer *taken_buf = nullptr;
            egl::surface_descriptor_t taken_sd {};
            uint64_t taken_seq = 0;
            {
              std::lock_guard<std::mutex> lock(mutex_);
              if (reinit_requested_) {
                return capture_e::reinit;
              }
              if (stop_requested_ || stream_ended_) {
                return capture_e::ok;
              }
              if (dmabuf_staged_buf_) {
                taken_buf = dmabuf_staged_buf_;
                dmabuf_staged_buf_ = nullptr;
                taken_sd = dmabuf_staged_sd_;
                frame_ts = dmabuf_staged_ts_;
                taken_seq = dmabuf_staged_seq_;
                got_frame = true;
              }
            }
            if (!got_frame) {
              continue;
            }

            auto lease = std::make_shared<pw_buffer_lease_t>();
            lease->owner = weak_from_this();
            lease->active_leases = active_leases_;
            lease->buf = taken_buf;
            if (active_leases_) {
              const int64_t cur_leases = active_leases_->fetch_add(1, std::memory_order_relaxed) + 1;
              int64_t prev_max = max_active_leases_.load(std::memory_order_relaxed);
              while (cur_leases > prev_max && !max_active_leases_.compare_exchange_weak(prev_max, cur_leases, std::memory_order_relaxed)) {
              }
            }

            bool dup_ok = true;
            dimg->sd = {};
            std::fill_n(dimg->sd.fds, 4, -1);
            dimg->sd.width = taken_sd.width;
            dimg->sd.height = taken_sd.height;
            dimg->sd.fourcc = taken_sd.fourcc;
            dimg->sd.modifier = taken_sd.modifier;
            for (int i = 0; i < 4; ++i) {
              dimg->sd.pitches[i] = taken_sd.pitches[i];
              dimg->sd.offsets[i] = taken_sd.offsets[i];
              if (taken_sd.fds[i] >= 0) {
                const int dup_fd = fcntl(taken_sd.fds[i], F_DUPFD_CLOEXEC, 0);
                if (dup_fd < 0) {
                  dup_ok = false;
                  break;
                }
                dimg->sd.fds[i] = dup_fd;
              }
            }
            if (!dup_ok) {
              dimg->reset();
              lease.reset();
              BOOST_LOG(warning) << "Failed to duplicate PipeWire DMA-BUF fd; skipping frame"sv;
              continue;
            }

            dimg->lease = std::move(lease);
            dimg->sequence = ++dmabuf_img_seq_;
            dimg->data = nullptr;
            dimg->frame_timestamp = frame_ts;
            last_seq = taken_seq;
          } else
#endif
          {
            auto *pimg = static_cast<pw_shm_img_t *>(img_out.get());
            {
              std::lock_guard<std::mutex> lock(mutex_);
              if (reinit_requested_) {
                return capture_e::reinit;
              }
              if (stop_requested_ || stream_ended_) {
                return capture_e::ok;
              }
              if (!front_buf_.empty() && front_seq_ != last_seq) {
                // Swap ownership in O(1) so frame_ts always matches the exact swapped pixels
                // and we avoid a second full-frame CPU memcpy (REV-016).
                if (pimg->storage.size() != front_buf_.size()) {
                  pimg->storage.resize(front_buf_.size());
                }
                std::swap(pimg->storage, front_buf_);
                pimg->data = pimg->storage.data();
                frame_ts = front_ts_;
                last_seq = front_seq_;
                last_consumed_seq_ = last_seq;
                got_frame = true;
              }
            }
            if (!got_frame) {
              continue;
            }
            pimg->frame_timestamp = frame_ts;
          }

          const auto now = std::chrono::steady_clock::now();
          if (last_push_ts.time_since_epoch().count() != 0) {
            const double gap_ms = std::chrono::duration<double, std::milli>(now - last_push_ts).count();
            telem_max_gap_ms = std::max(telem_max_gap_ms, gap_ms);
          }
          last_push_ts = now;
          ++telem_pushed;

          const double elapsed_s = std::chrono::duration<double>(now - telem_start).count();
          if (elapsed_s >= 5.0) {
            const uint64_t pw_rx = pw_frames_.exchange(0, std::memory_order_relaxed);
            const uint64_t pw_ov = pw_overwritten_.exchange(0, std::memory_order_relaxed);
            const uint64_t pw_drop = pw_dropped_.load(std::memory_order_relaxed);
            const int64_t cur_leases = active_leases_ ? active_leases_->load(std::memory_order_relaxed) : 0;
            const int64_t max_leases = max_active_leases_.exchange(cur_leases, std::memory_order_relaxed);
            BOOST_LOG(debug) << "PipeWire pacing ("sv << elapsed_s << "s, mode="sv << (is_dmabuf ? "dmabuf"sv : "shm"sv)
                             << "): pw_fps="sv << (pw_rx / elapsed_s)
                             << " pushed_fps="sv << (telem_pushed / elapsed_s)
                             << " overwritten="sv << pw_ov
                             << " dropped="sv << pw_drop
                             << " leases="sv << cur_leases << '/' << max_leases
                             << " max_gap_ms="sv << telem_max_gap_ms;
            telem_start = now;
            telem_pushed = 0;
            telem_max_gap_ms = 0.0;
          }

          if (is_dmabuf && mutter_vdisplay::is_shm_fallback_requested()) {
            BOOST_LOG(warning) << "Triggering PipeWire reinit into SHM fallback after DMA-BUF import failure"sv;
            return capture_e::reinit;
          }

          if (!push_captured_image_cb(std::move(img_out), true)) {
            return capture_e::ok;
          }
        }
      }

      std::shared_ptr<img_t> alloc_img() override {
#ifdef SUNSHINE_BUILD_VAAPI
        if (use_dmabuf_) {
          auto img = std::make_shared<pw_dmabuf_img_t>();
          img->width = width;
          img->height = height;
          img->sequence = 0;
          img->serial = std::numeric_limits<decltype(img->serial)>::max();
          img->data = nullptr;
          img->sd = {};
          std::fill_n(img->sd.fds, 4, -1);
          return img;
        }
#endif
        auto img = std::make_shared<pw_shm_img_t>();
        img->width = width;
        img->height = height;
        img->pixel_pitch = 4;
        img->row_pitch = img->pixel_pitch * width;
        img->storage.resize(static_cast<size_t>(height) * static_cast<size_t>(img->row_pitch));
        img->data = img->storage.data();
        return img;
      }

      int dummy_img(img_t *img) override {
#ifdef SUNSHINE_BUILD_VAAPI
        if (use_dmabuf_) {
          return 0;
        }
#endif
        if (img && img->data && img->height > 0 && img->row_pitch > 0) {
          std::memset(img->data, 0, static_cast<size_t>(img->height) * static_cast<size_t>(img->row_pitch));
        }
        return 0;
      }

      std::unique_ptr<avcodec_encode_device_t> make_avcodec_encode_device(pix_fmt_e /*pix_fmt*/) override {
#ifdef SUNSHINE_BUILD_VAAPI
        if (mem_type == mem_type_e::vaapi) {
          return va::make_avcodec_encode_device(width, height, 0, 0, use_dmabuf_);
        }
#endif
        return std::make_unique<avcodec_encode_device_t>();
      }

      void requeue_buffer(pw_buffer *buf) {
        if (!buf) {
          return;
        }
        std::lock_guard<std::mutex> td_lock(teardown_mutex_);
        if (torn_down_ || !loop_ || !stream_) {
          return;
        }
        pw_thread_loop_lock(loop_);
        if (stream_) {
          pw_stream_queue_buffer(stream_, buf);
        }
        pw_thread_loop_unlock(loop_);
      }

      mem_type_e mem_type = mem_type_e::system;
      std::chrono::nanoseconds delay {};

    private:
      void reset_stream_state() {
        std::lock_guard<std::mutex> td_lock(teardown_mutex_);
        torn_down_ = false;
        std::lock_guard<std::mutex> lock(mutex_);
        format_negotiated_ = false;
        ever_streamed_ = false;
        stream_error_ = false;
        stream_ended_ = false;
        stop_requested_ = false;
        reinit_requested_ = false;
        stream_error_msg_.clear();
        use_dmabuf_ = false;
        attempt_dmabuf_ = false;
        negotiated_modifier_ = DRM_FORMAT_MOD_INVALID;
        drm_fourcc_ = 0;
        front_buf_.clear();
        back_buf_.clear();
        front_seq_ = 0;
        dmabuf_staged_buf_ = nullptr;
        dmabuf_staged_sd_ = {};
        dmabuf_staged_seq_ = 0;
      }

      void push_enum_format_pod(spa_pod_builder *b, bool dmabuf_mode, uint32_t req_w, uint32_t req_h, uint32_t req_fps, bool is_physical, bool fixated_mod, uint32_t fix_spa_format, uint64_t fix_modifier) {
        spa_pod_frame obj_frame {};
        spa_pod_frame choice_frame {};

        spa_pod_builder_push_object(b, &obj_frame, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
        spa_pod_builder_prop(b, SPA_FORMAT_mediaType, 0);
        spa_pod_builder_id(b, SPA_MEDIA_TYPE_video);
        spa_pod_builder_prop(b, SPA_FORMAT_mediaSubtype, 0);
        spa_pod_builder_id(b, SPA_MEDIA_SUBTYPE_raw);

        spa_pod_builder_prop(b, SPA_FORMAT_VIDEO_format, 0);
        if (fixated_mod && fix_spa_format != 0) {
          spa_pod_builder_id(b, fix_spa_format);
        } else {
          spa_pod_builder_push_choice(b, &choice_frame, SPA_CHOICE_Enum, 0);
          spa_pod_builder_id(b, SPA_VIDEO_FORMAT_BGRx);
          spa_pod_builder_id(b, SPA_VIDEO_FORMAT_BGRx);
          spa_pod_builder_id(b, SPA_VIDEO_FORMAT_BGRA);
          spa_pod_builder_pop(b, &choice_frame);
        }

        if (dmabuf_mode) {
          if (fixated_mod) {
            spa_pod_builder_prop(b, SPA_FORMAT_VIDEO_modifier, SPA_POD_PROP_FLAG_MANDATORY);
            spa_pod_builder_long(b, static_cast<int64_t>(fix_modifier));
          } else {
            spa_pod_builder_prop(b, SPA_FORMAT_VIDEO_modifier, SPA_POD_PROP_FLAG_MANDATORY | SPA_POD_PROP_FLAG_DONT_FIXATE);
            spa_pod_builder_push_choice(b, &choice_frame, SPA_CHOICE_Enum, 0);
            spa_pod_builder_long(b, static_cast<int64_t>(DRM_FORMAT_MOD_LINEAR));
            spa_pod_builder_long(b, static_cast<int64_t>(DRM_FORMAT_MOD_LINEAR));
            spa_pod_builder_long(b, static_cast<int64_t>(I915_FORMAT_MOD_Y_TILED));
            spa_pod_builder_long(b, static_cast<int64_t>(I915_FORMAT_MOD_X_TILED));
            spa_pod_builder_long(b, static_cast<int64_t>(DRM_FORMAT_MOD_INVALID));
            spa_pod_builder_pop(b, &choice_frame);
          }
        }

        spa_rectangle target_rect {req_w, req_h};
        spa_pod_builder_prop(b, SPA_FORMAT_VIDEO_size, 0);
        if (is_physical && !fixated_mod) {
          spa_pod_builder_push_choice(b, &choice_frame, SPA_CHOICE_Range, 0);
          spa_pod_builder_rectangle(b, target_rect.width, target_rect.height);
          spa_pod_builder_rectangle(b, 2, 2);
          spa_pod_builder_rectangle(b, mutter_pw_frame::max_dimension, mutter_pw_frame::max_dimension);
          spa_pod_builder_pop(b, &choice_frame);
        } else {
          spa_pod_builder_rectangle(b, target_rect.width, target_rect.height);
        }

        spa_pod_builder_prop(b, SPA_FORMAT_VIDEO_framerate, 0);
        spa_pod_builder_fraction(b, 0, 1);

        spa_pod_builder_prop(b, SPA_FORMAT_VIDEO_maxFramerate, 0);
        spa_pod_builder_push_choice(b, &choice_frame, SPA_CHOICE_Range, 0);
        spa_pod_builder_fraction(b, req_fps, 1);
        spa_pod_builder_fraction(b, 1, 1);
        spa_pod_builder_fraction(b, req_fps, 1);
        spa_pod_builder_pop(b, &choice_frame);

        spa_pod_builder_pop(b, &obj_frame);
      }

      bool init_stream_attempt(bool dmabuf_mode, uint32_t req_w, uint32_t req_h, uint32_t req_fps, bool is_physical) {
        {
          std::lock_guard<std::mutex> lock(mutex_);
          attempt_dmabuf_ = dmabuf_mode;
          use_dmabuf_ = false;
        }

        loop_ = pw_thread_loop_new("apollo-pw", nullptr);
        if (!loop_) {
          BOOST_LOG(error) << "Failed to create PipeWire thread loop"sv;
          return false;
        }

        context_ = pw_context_new(pw_thread_loop_get_loop(loop_), nullptr, 0);
        if (!context_) {
          BOOST_LOG(error) << "Failed to create PipeWire context"sv;
          teardown_pipewire();
          return false;
        }

        core_ = pw_context_connect(context_, nullptr, 0);
        if (!core_) {
          BOOST_LOG(error) << "Failed to connect to PipeWire daemon"sv;
          teardown_pipewire();
          return false;
        }

        auto *props = pw_properties_new(
          PW_KEY_MEDIA_TYPE, "Video",
          PW_KEY_MEDIA_CATEGORY, "Capture",
          PW_KEY_MEDIA_ROLE, "Screen",
          nullptr
        );
        stream_ = pw_stream_new(core_, "apollo-mutter-capture", props);
        if (!stream_) {
          BOOST_LOG(error) << "Failed to create PipeWire stream"sv;
          teardown_pipewire();
          return false;
        }

        stream_events_ = {};
        stream_events_.version = PW_VERSION_STREAM_EVENTS;
        stream_events_.state_changed = &pw_display_t::on_state_changed;
        stream_events_.param_changed = &pw_display_t::on_param_changed;
        stream_events_.process = &pw_display_t::on_process;
        pw_stream_add_listener(stream_, &stream_listener_, &stream_events_, this);

        uint8_t pod_buffer[1024];
        spa_pod_builder b = SPA_POD_BUILDER_INIT(pod_buffer, sizeof(pod_buffer));
        push_enum_format_pod(&b, dmabuf_mode, req_w, req_h, req_fps, is_physical, false, 0, 0);
        const spa_pod *params[1] = {reinterpret_cast<const spa_pod *>(pod_buffer)};

        const auto flags = dmabuf_mode
          ? static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT)
          : static_cast<pw_stream_flags>(PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS);

        const int connect_res = pw_stream_connect(stream_, PW_DIRECTION_INPUT, node_id_, flags, params, 1);
        if (connect_res < 0) {
          BOOST_LOG(error) << "pw_stream_connect failed for node "sv << node_id_ << ": "sv << spa_strerror(connect_res);
          teardown_pipewire();
          return false;
        }

        const int loop_res = pw_thread_loop_start(loop_);
        if (loop_res < 0) {
          BOOST_LOG(error) << "pw_thread_loop_start failed: "sv << spa_strerror(loop_res);
          teardown_pipewire();
          return false;
        }

        const auto timeout = dmabuf_mode ? kDmabufNegotiationTimeout : kShmNegotiationTimeout;
        bool need_teardown = false;
        {
          std::unique_lock<std::mutex> lock(mutex_);
          const bool signaled = cv_.wait_for(lock, timeout, [this, dmabuf_mode]() {
            const bool ready = dmabuf_mode ? (format_negotiated_ && ever_streamed_) : format_negotiated_;
            return ready || stream_error_ || stop_requested_;
          });
          if (!signaled) {
            BOOST_LOG(warning) << "Timed out waiting for PipeWire "sv << (dmabuf_mode ? "DMA-BUF"sv : "SHM"sv)
                               << " negotiation on node "sv << node_id_;
            need_teardown = true;
          } else if (stream_error_) {
            BOOST_LOG(warning) << "PipeWire "sv << (dmabuf_mode ? "DMA-BUF"sv : "SHM"sv)
                               << " stream error during negotiation on node "sv << node_id_
                               << ": "sv << (stream_error_msg_.empty() ? "unknown error" : stream_error_msg_);
            need_teardown = true;
          } else if (stop_requested_) {
            need_teardown = true;
          }
        }
        if (need_teardown) {
          // MUST call teardown_pipewire() outside mutex_ to avoid deadlock with PW callbacks.
          teardown_pipewire();
          return false;
        }
        return true;
      }

      static void on_state_changed(void *userdata, pw_stream_state /*old_state*/, pw_stream_state new_state, const char *err_msg) {
        auto *self = static_cast<pw_display_t *>(userdata);
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (new_state == PW_STREAM_STATE_STREAMING) {
          self->ever_streamed_ = true;
          self->cv_.notify_all();
        } else if (new_state == PW_STREAM_STATE_ERROR) {
          self->stream_error_ = true;
          self->stream_error_msg_ = err_msg ? err_msg : "PipeWire stream entered error state";
          BOOST_LOG(error) << "PipeWire stream state ERROR: "sv << self->stream_error_msg_;
          self->cv_.notify_all();
        } else if (new_state == PW_STREAM_STATE_UNCONNECTED && self->ever_streamed_) {
          self->stream_ended_ = true;
          self->cv_.notify_all();
        }
      }

      static void on_param_changed(void *userdata, uint32_t id, const spa_pod *param) {
        auto *self = static_cast<pw_display_t *>(userdata);
        if (!param || id != SPA_PARAM_Format) {
          return;
        }

        spa_video_info_raw info {};
        if (spa_format_video_raw_parse(param, &info) < 0) {
          std::lock_guard<std::mutex> lock(self->mutex_);
          self->stream_error_ = true;
          self->stream_error_msg_ = "Failed to parse negotiated SPA_PARAM_Format";
          self->cv_.notify_all();
          return;
        }

        if ((info.format != SPA_VIDEO_FORMAT_BGRx && info.format != SPA_VIDEO_FORMAT_BGRA) ||
            info.size.width == 0 || info.size.height == 0) {
          std::lock_guard<std::mutex> lock(self->mutex_);
          self->stream_error_ = true;
          self->stream_error_msg_ = "Unsupported negotiated video format or zero dimensions";
          self->cv_.notify_all();
          return;
        }

        const uint32_t negotiated_w = info.size.width;
        const uint32_t negotiated_h = info.size.height;
        size_t stride_sz = 0;
        size_t frame_bytes_sz = 0;
        if (!mutter_pw_frame::compute_layout(negotiated_w, negotiated_h, stride_sz, frame_bytes_sz)) {
          std::lock_guard<std::mutex> lock(self->mutex_);
          self->stream_error_ = true;
          self->stream_error_msg_ = "Unsupported negotiated video dimensions";
          self->cv_.notify_all();
          return;
        }

        const auto *mod_prop = spa_pod_find_prop(param, nullptr, SPA_FORMAT_VIDEO_modifier);
        bool attempt_dmabuf = false;
        {
          std::lock_guard<std::mutex> lock(self->mutex_);
          attempt_dmabuf = self->attempt_dmabuf_;
        }

        if (attempt_dmabuf && mod_prop) {
          if (mod_prop->flags & SPA_POD_PROP_FLAG_DONT_FIXATE) {
            std::vector<uint64_t> offered;
            if (!extract_offered_modifiers(mod_prop, offered)) {
              std::lock_guard<std::mutex> lock(self->mutex_);
              self->stream_error_ = true;
              self->stream_error_msg_ = "No usable DRM modifiers offered for DMA-BUF";
              self->cv_.notify_all();
              return;
            }
            const uint64_t chosen_mod = choose_preferred_modifier(offered);
            uint8_t fix_pod[1024];
            spa_pod_builder b = SPA_POD_BUILDER_INIT(fix_pod, sizeof(fix_pod));
            self->push_enum_format_pod(&b, true, negotiated_w, negotiated_h, self->req_fps_, self->is_physical_, true, info.format, chosen_mod);
            const spa_pod *params[1] = {reinterpret_cast<const spa_pod *>(fix_pod)};
            pw_stream_update_params(self->stream_, params, 1);
            return;
          }

          const uint64_t negotiated_mod = static_cast<uint64_t>(info.modifier);
          const uint32_t fourcc = spa_format_to_drm_fourcc(info.format);
          if (fourcc == 0) {
            std::lock_guard<std::mutex> lock(self->mutex_);
            self->stream_error_ = true;
            self->stream_error_msg_ = "Unsupported DRM fourcc for DMA-BUF format";
            self->cv_.notify_all();
            return;
          }

          {
            std::lock_guard<std::mutex> lock(self->mutex_);
            if (self->format_negotiated_ &&
                (static_cast<uint32_t>(self->width) != negotiated_w ||
                 static_cast<uint32_t>(self->height) != negotiated_h ||
                 self->negotiated_modifier_ != negotiated_mod ||
                 self->drm_fourcc_ != fourcc)) {
              self->reinit_requested_ = true;
              self->cv_.notify_all();
              return;
            }
            self->width = static_cast<int>(negotiated_w);
            self->height = static_cast<int>(negotiated_h);
            self->use_dmabuf_ = true;
            self->negotiated_modifier_ = negotiated_mod;
            self->drm_fourcc_ = fourcc;
            self->format_negotiated_ = true;
          }

          uint8_t buf_pod[256];
          spa_pod_builder b = SPA_POD_BUILDER_INIT(buf_pod, sizeof(buf_pod));
          spa_pod_frame obj_frame {};
          spa_pod_frame choice_frame {};

          spa_pod_builder_push_object(&b, &obj_frame, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers);
          spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_buffers, 0);
          spa_pod_builder_push_choice(&b, &choice_frame, SPA_CHOICE_Range, 0);
          spa_pod_builder_int(&b, 6);
          spa_pod_builder_int(&b, 4);
          spa_pod_builder_int(&b, 8);
          spa_pod_builder_pop(&b, &choice_frame);
          spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_blocks, 0);
          spa_pod_builder_push_choice(&b, &choice_frame, SPA_CHOICE_Range, 0);
          spa_pod_builder_int(&b, 1);
          spa_pod_builder_int(&b, 1);
          spa_pod_builder_int(&b, 4);
          spa_pod_builder_pop(&b, &choice_frame);
          spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_dataType, 0);
          spa_pod_builder_int(&b, 1 << SPA_DATA_DmaBuf);

          const spa_pod *params[1] = {static_cast<const spa_pod *>(spa_pod_builder_pop(&b, &obj_frame))};
          pw_stream_update_params(self->stream_, params, 1);
          self->cv_.notify_all();
          return;
        }

        if (attempt_dmabuf && !mod_prop) {
          std::lock_guard<std::mutex> lock(self->mutex_);
          if (self->format_negotiated_ && self->use_dmabuf_) {
            BOOST_LOG(warning) << "PipeWire renegotiated format without DMA-BUF modifier; requesting reinit"sv;
            self->reinit_requested_ = true;
          } else {
            self->stream_error_ = true;
            self->stream_error_msg_ = "PipeWire producer did not advertise SPA_FORMAT_VIDEO_modifier";
          }
          self->cv_.notify_all();
          return;
        }

        const uint32_t stride = static_cast<uint32_t>(stride_sz);
        const uint32_t frame_bytes = static_cast<uint32_t>(frame_bytes_sz);

        {
          std::lock_guard<std::mutex> lock(self->mutex_);
          if (self->format_negotiated_ &&
              (static_cast<uint32_t>(self->width) != negotiated_w || static_cast<uint32_t>(self->height) != negotiated_h)) {
            self->reinit_requested_ = true;
            self->cv_.notify_all();
            return;
          }
          self->width = static_cast<int>(negotiated_w);
          self->height = static_cast<int>(negotiated_h);
          self->use_dmabuf_ = false;
          self->front_buf_.resize(frame_bytes);
          self->back_buf_.resize(frame_bytes);
          self->format_negotiated_ = true;
        }

        // Request SHM (MemFd | MemPtr) buffers cleanly for va_ram_t encoding (ADR-008 fallback).
        uint8_t buf_pod[256];
        spa_pod_builder b = SPA_POD_BUILDER_INIT(buf_pod, sizeof(buf_pod));
        spa_pod_frame obj_frame {};
        spa_pod_frame choice_frame {};

        spa_pod_builder_push_object(&b, &obj_frame, SPA_TYPE_OBJECT_ParamBuffers, SPA_PARAM_Buffers);
        spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_buffers, 0);
        spa_pod_builder_push_choice(&b, &choice_frame, SPA_CHOICE_Range, 0);
        spa_pod_builder_int(&b, 4);
        spa_pod_builder_int(&b, 2);
        spa_pod_builder_int(&b, 8);
        spa_pod_builder_pop(&b, &choice_frame);
        spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_blocks, 0);
        spa_pod_builder_int(&b, 1);
        spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_size, 0);
        spa_pod_builder_int(&b, static_cast<int32_t>(frame_bytes));
        spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_stride, 0);
        spa_pod_builder_int(&b, static_cast<int32_t>(stride));
        spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_align, 0);
        spa_pod_builder_int(&b, 16);
        spa_pod_builder_prop(&b, SPA_PARAM_BUFFERS_dataType, 0);
        spa_pod_builder_int(&b, (1 << SPA_DATA_MemFd) | (1 << SPA_DATA_MemPtr));

        const spa_pod *params[1] = {static_cast<const spa_pod *>(spa_pod_builder_pop(&b, &obj_frame))};
        pw_stream_update_params(self->stream_, params, 1);
        self->cv_.notify_all();
      }

      static void on_process(void *userdata) {
        auto *self = static_cast<pw_display_t *>(userdata);
        pw_buffer *latest = nullptr;
        pw_buffer *buf = nullptr;

        // Drain queue and keep only the newest frame to minimize latency.
        while ((buf = pw_stream_dequeue_buffer(self->stream_)) != nullptr) {
          if (latest) {
            pw_stream_queue_buffer(self->stream_, latest);
            self->pw_overwritten_.fetch_add(1, std::memory_order_relaxed);
          }
          latest = buf;
        }
        if (!latest) {
          return;
        }

        auto *spa_buf = latest->buffer;
        if (!spa_buf || spa_buf->n_datas < 1) {
          pw_stream_queue_buffer(self->stream_, latest);
          return;
        }

        const auto now = std::chrono::steady_clock::now();
        bool dmabuf_mode = false;
        int cur_w = 0;
        int cur_h = 0;
        uint32_t fourcc = 0;
        uint64_t mod = DRM_FORMAT_MOD_INVALID;
        {
          std::lock_guard<std::mutex> lock(self->mutex_);
          dmabuf_mode = self->use_dmabuf_;
          cur_w = self->width;
          cur_h = self->height;
          fourcc = self->drm_fourcc_;
          mod = self->negotiated_modifier_;
        }

        if (dmabuf_mode) {
          auto &d0 = spa_buf->datas[0];
          if (!d0.chunk || d0.chunk->size == 0) {
            pw_stream_queue_buffer(self->stream_, latest);
            return;
          }
          if (d0.type != SPA_DATA_DmaBuf || d0.fd < 0 || cur_w <= 0 || cur_h <= 0 || fourcc == 0) {
            pw_stream_queue_buffer(self->stream_, latest);
            return;
          }

#ifdef SUNSHINE_BUILD_VAAPI
          egl::surface_descriptor_t sd {};
          sd.width = cur_w;
          sd.height = cur_h;
          sd.fourcc = fourcc;
          sd.modifier = mod;
          std::fill_n(sd.fds, 4, -1);

          const uint32_t planes = std::min<uint32_t>(spa_buf->n_datas, 4u);
          bool valid_planes = true;
          for (uint32_t i = 0; i < planes; ++i) {
            const auto &d = spa_buf->datas[i];
            if (d.type != SPA_DATA_DmaBuf || d.fd < 0 || !d.chunk || d.chunk->stride <= 0) {
              valid_planes = false;
              break;
            }
            sd.fds[i] = static_cast<int>(d.fd);
            sd.offsets[i] = d.chunk->offset;
            sd.pitches[i] = static_cast<uint32_t>(d.chunk->stride);
          }
          if (!valid_planes) {
            pw_stream_queue_buffer(self->stream_, latest);
            const uint64_t n = self->pw_dropped_.fetch_add(1, std::memory_order_relaxed) + 1;
            if (n == 1 || n % 60 == 0) {
              BOOST_LOG(warning) << "Dropping invalid PipeWire DMA-BUF frame #"sv << n;
            }
            return;
          }

          pw_buffer *superseded = nullptr;
          {
            std::lock_guard<std::mutex> lock(self->mutex_);
            superseded = self->dmabuf_staged_buf_;
            self->dmabuf_staged_buf_ = latest;
            self->dmabuf_staged_sd_ = sd;
            self->dmabuf_staged_ts_ = now;
            ++self->dmabuf_staged_seq_;
            self->cv_.notify_one();
          }
          if (superseded) {
            pw_stream_queue_buffer(self->stream_, superseded);
            self->pw_overwritten_.fetch_add(1, std::memory_order_relaxed);
          }
          self->pw_frames_.fetch_add(1, std::memory_order_relaxed);
          return;
#else
          pw_stream_queue_buffer(self->stream_, latest);
          return;
#endif
        }

        // SHM fallback path: copy into PW-thread-private back_buf_ WITHOUT holding mutex_,
        // then O(1) swap into front_buf_ with matching timestamp (REV-016).
        auto requeue = util::fail_guard([self, latest]() {
          pw_stream_queue_buffer(self->stream_, latest);
        });

        auto &d = spa_buf->datas[0];
        if (!d.data || !d.chunk) {
          return;
        }
        // Mutter's embedded-cursor stream reports cursor-only updates as zero-sized chunks.
        if (d.chunk->size == 0) {
          return;
        }
        if (d.type != SPA_DATA_MemFd && d.type != SPA_DATA_MemPtr) {
          return;
        }
        if (d.chunk->stride < 0 || (d.maxsize > 0 &&
                                    (d.chunk->offset > d.maxsize || d.chunk->size > d.maxsize - d.chunk->offset))) {
          return;
        }

        size_t expected_stride = 0;
        size_t expected_bytes = 0;
        if (cur_w <= 0 || cur_h <= 0 ||
            !mutter_pw_frame::compute_layout(static_cast<uint32_t>(cur_w), static_cast<uint32_t>(cur_h), expected_stride, expected_bytes)) {
          return;
        }
        if (self->back_buf_.size() != expected_bytes) {
          self->back_buf_.resize(expected_bytes);
        }

        const auto *src_base = static_cast<const uint8_t *>(d.data) + d.chunk->offset;
        const size_t src_stride = d.chunk->stride > 0 ? static_cast<size_t>(d.chunk->stride) : 0;
        if (!mutter_pw_frame::copy_complete_frame(
              self->back_buf_.data(),
              self->back_buf_.size(),
              src_base,
              d.chunk->size,
              src_stride,
              static_cast<uint32_t>(cur_w),
              static_cast<uint32_t>(cur_h)
            )) {
          const uint64_t n = self->pw_dropped_.fetch_add(1, std::memory_order_relaxed) + 1;
          if (n == 1 || n % 60 == 0) {
            BOOST_LOG(warning) << "Dropping incomplete PipeWire frame #"sv << n
                               << " (chunk size="sv << d.chunk->size << ", stride="sv << d.chunk->stride
                               << ", expected "sv << cur_w << 'x' << cur_h << ')';
          }
          return;
        }

        {
          std::lock_guard<std::mutex> lock(self->mutex_);
          if (self->width != cur_w || self->height != cur_h) {
            return;
          }
          if (self->front_seq_ > self->last_consumed_seq_) {
            self->pw_overwritten_.fetch_add(1, std::memory_order_relaxed);
          }
          std::swap(self->front_buf_, self->back_buf_);
          self->front_ts_ = now;
          ++self->front_seq_;
          self->cv_.notify_one();
        }
        self->pw_frames_.fetch_add(1, std::memory_order_relaxed);
      }

      void teardown_pipewire() {
        std::lock_guard<std::mutex> td_lock(teardown_mutex_);
        if (torn_down_) {
          return;
        }
        torn_down_ = true;

        if (loop_) {
          pw_thread_loop_lock(loop_);
          pw_buffer *pending = nullptr;
          {
            std::lock_guard<std::mutex> lock(mutex_);
            pending = dmabuf_staged_buf_;
            dmabuf_staged_buf_ = nullptr;
          }
          if (pending && stream_) {
            pw_stream_queue_buffer(stream_, pending);
          }
          if (stream_) {
            pw_stream_destroy(stream_);
            stream_ = nullptr;
          }
          pw_thread_loop_unlock(loop_);
          pw_thread_loop_stop(loop_);
        } else if (stream_) {
          pw_stream_destroy(stream_);
          stream_ = nullptr;
        }

        if (core_) {
          pw_core_disconnect(core_);
          core_ = nullptr;
        }
        if (context_) {
          pw_context_destroy(context_);
          context_ = nullptr;
        }
        if (loop_) {
          pw_thread_loop_destroy(loop_);
          loop_ = nullptr;
        }
      }

      uint32_t node_id_ = 0;
      uint32_t req_w_ = 1920;
      uint32_t req_h_ = 1080;
      uint32_t req_fps_ = 60;
      bool is_physical_ = false;
      bool probe_only_ = false;

      pw_thread_loop *loop_ = nullptr;
      pw_context *context_ = nullptr;
      pw_core *core_ = nullptr;
      pw_stream *stream_ = nullptr;
      spa_hook stream_listener_ {};
      pw_stream_events stream_events_ {};

      std::mutex teardown_mutex_;
      bool torn_down_ = false;

      std::mutex mutex_;
      std::condition_variable cv_;
      bool format_negotiated_ = false;
      bool ever_streamed_ = false;
      bool stream_error_ = false;
      bool stream_ended_ = false;
      bool stop_requested_ = false;
      bool reinit_requested_ = false;
      bool attempt_dmabuf_ = false;
      bool use_dmabuf_ = false;
      uint32_t drm_fourcc_ = 0;
      uint64_t negotiated_modifier_ = DRM_FORMAT_MOD_INVALID;
      std::string stream_error_msg_;

      // SHM double-buffered handoff (back_buf_ owned solely by PipeWire RT thread).
      std::vector<uint8_t> back_buf_;
      std::vector<uint8_t> front_buf_;
      std::chrono::steady_clock::time_point front_ts_;
      uint64_t front_seq_ = 0;
      uint64_t last_consumed_seq_ = 0;

      // DMA-BUF single staged newest frame (guarded by mutex_).
      pw_buffer *dmabuf_staged_buf_ = nullptr;
#ifdef SUNSHINE_BUILD_VAAPI
      egl::surface_descriptor_t dmabuf_staged_sd_ {};
#endif
      std::chrono::steady_clock::time_point dmabuf_staged_ts_;
      uint64_t dmabuf_staged_seq_ = 0;
      uint64_t dmabuf_img_seq_ = 0;

      // Lightweight pacing counters (REV-017, REV-022).
      std::shared_ptr<std::atomic<int64_t>> active_leases_ {std::make_shared<std::atomic<int64_t>>(0)};
      std::atomic<int64_t> max_active_leases_ {0};
      std::atomic<uint64_t> pw_frames_ {0};
      std::atomic<uint64_t> pw_overwritten_ {0};
      std::atomic<uint64_t> pw_dropped_ {0};
    };
  }  // namespace

  std::vector<std::string> mutter_pw_display_names() {
    if (auto active = mutter_vdisplay::active_session()) {
      return {active->display_name};
    }
    if (mutter_vdisplay::is_available()) {
      return {std::string(kProbeDisplayName)};
    }
    return {};
  }

  std::shared_ptr<display_t> mutter_pw_display(mem_type_e hwdevice_type, const std::string &display_name, const ::video::config_t &config) {
    auto disp = std::make_shared<pw_display_t>();
    if (disp->init(hwdevice_type, display_name, config)) {
      return nullptr;
    }
    return disp;
  }
}  // namespace platf
