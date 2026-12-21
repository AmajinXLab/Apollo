/**
 * @file src/platform/linux/pipewire_grab.cpp
 * @brief PipeWire capture backend for GNOME Mutter ScreenCast virtual displays (ADR-003).
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <cstring>
#include <memory>
#include <mutex>
#include <string>
#include <string_view>
#include <thread>
#include <vector>

#include <pipewire/pipewire.h>
#include <spa/param/video/format-utils.h>
#include <spa/param/video/raw-utils.h>
#include <spa/pod/builder.h>
#include <spa/utils/result.h>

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
    constexpr auto kNegotiationTimeout = std::chrono::seconds(5);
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

    struct pw_img_t: public img_t {
      ~pw_img_t() override {
        delete[] data;
        data = nullptr;
      }
    };

    class pw_display_t: public display_t {
    public:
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

        width = static_cast<int>(req_w);
        height = static_cast<int>(req_h);
        env_width = width;
        env_height = height;
        offset_x = 0;
        offset_y = 0;

        loop_ = pw_thread_loop_new("apollo-pw", nullptr);
        if (!loop_) {
          BOOST_LOG(error) << "Failed to create PipeWire thread loop"sv;
          return -1;
        }

        context_ = pw_context_new(pw_thread_loop_get_loop(loop_), nullptr, 0);
        if (!context_) {
          BOOST_LOG(error) << "Failed to create PipeWire context"sv;
          teardown_pipewire();
          return -1;
        }

        core_ = pw_context_connect(context_, nullptr, 0);
        if (!core_) {
          BOOST_LOG(error) << "Failed to connect to PipeWire daemon"sv;
          teardown_pipewire();
          return -1;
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
          return -1;
        }

        stream_events_ = {};
        stream_events_.version = PW_VERSION_STREAM_EVENTS;
        stream_events_.state_changed = &pw_display_t::on_state_changed;
        stream_events_.param_changed = &pw_display_t::on_param_changed;
        stream_events_.process = &pw_display_t::on_process;
        pw_stream_add_listener(stream_, &stream_listener_, &stream_events_, this);

        // Build SPA_PARAM_EnumFormat with VFR framerate=0/1 and maxFramerate range (Phase 0 & T-011).
        uint8_t pod_buffer[1024];
        spa_pod_builder b = SPA_POD_BUILDER_INIT(pod_buffer, sizeof(pod_buffer));
        spa_pod_frame obj_frame {};
        spa_pod_frame choice_frame {};

        spa_pod_builder_push_object(&b, &obj_frame, SPA_TYPE_OBJECT_Format, SPA_PARAM_EnumFormat);
        spa_pod_builder_prop(&b, SPA_FORMAT_mediaType, 0);
        spa_pod_builder_id(&b, SPA_MEDIA_TYPE_video);
        spa_pod_builder_prop(&b, SPA_FORMAT_mediaSubtype, 0);
        spa_pod_builder_id(&b, SPA_MEDIA_SUBTYPE_raw);

        spa_pod_builder_prop(&b, SPA_FORMAT_VIDEO_format, 0);
        spa_pod_builder_push_choice(&b, &choice_frame, SPA_CHOICE_Enum, 0);
        spa_pod_builder_id(&b, SPA_VIDEO_FORMAT_BGRx);
        spa_pod_builder_id(&b, SPA_VIDEO_FORMAT_BGRx);
        spa_pod_builder_id(&b, SPA_VIDEO_FORMAT_BGRA);
        spa_pod_builder_pop(&b, &choice_frame);

        const bool is_physical = active && active->kind == mutter_vdisplay::session_kind_e::physical_monitor;

        spa_rectangle target_rect {};
        target_rect.width = req_w;
        target_rect.height = req_h;
        spa_pod_builder_prop(&b, SPA_FORMAT_VIDEO_size, 0);
        if (is_physical) {
          spa_pod_builder_push_choice(&b, &choice_frame, SPA_CHOICE_Range, 0);
          spa_pod_builder_rectangle(&b, target_rect.width, target_rect.height);
          spa_pod_builder_rectangle(&b, 2, 2);
          spa_pod_builder_rectangle(&b, mutter_pw_frame::max_dimension, mutter_pw_frame::max_dimension);
          spa_pod_builder_pop(&b, &choice_frame);
        } else {
          spa_pod_builder_rectangle(&b, target_rect.width, target_rect.height);
        }

        spa_pod_builder_prop(&b, SPA_FORMAT_VIDEO_framerate, 0);
        spa_pod_builder_fraction(&b, 0, 1);

        spa_pod_builder_prop(&b, SPA_FORMAT_VIDEO_maxFramerate, 0);
        spa_pod_builder_push_choice(&b, &choice_frame, SPA_CHOICE_Range, 0);
        spa_pod_builder_fraction(&b, req_fps, 1);
        spa_pod_builder_fraction(&b, 1, 1);
        spa_pod_builder_fraction(&b, req_fps, 1);
        spa_pod_builder_pop(&b, &choice_frame);

        const spa_pod *params[1];
        params[0] = static_cast<const spa_pod *>(spa_pod_builder_pop(&b, &obj_frame));

        const auto flags = static_cast<pw_stream_flags>(
          PW_STREAM_FLAG_AUTOCONNECT | PW_STREAM_FLAG_MAP_BUFFERS
        );
        int connect_res = pw_stream_connect(stream_, PW_DIRECTION_INPUT, node_id_, flags, params, 1);
        if (connect_res < 0) {
          BOOST_LOG(error) << "pw_stream_connect failed for node "sv << node_id_ << ": "sv << spa_strerror(connect_res);
          teardown_pipewire();
          return -1;
        }

        int loop_res = pw_thread_loop_start(loop_);
        if (loop_res < 0) {
          BOOST_LOG(error) << "pw_thread_loop_start failed: "sv << spa_strerror(loop_res);
          teardown_pipewire();
          return -1;
        }

        // Wait for format negotiation or error/timeout.
        bool need_teardown = false;
        {
          std::unique_lock<std::mutex> lock(mutex_);
          const bool signaled = cv_.wait_for(lock, kNegotiationTimeout, [this]() {
            return format_negotiated_ || stream_error_ || stop_requested_;
          });
          if (!signaled) {
            BOOST_LOG(error) << "Timed out waiting for PipeWire format negotiation on node "sv << node_id_;
            need_teardown = true;
          } else if (stream_error_) {
            BOOST_LOG(error) << "PipeWire stream error during negotiation on node "sv << node_id_
                             << ": "sv << (stream_error_msg_.empty() ? "unknown error" : stream_error_msg_);
            need_teardown = true;
          } else if (stop_requested_) {
            need_teardown = true;
          }
        }
        if (need_teardown) {
          // MUST call teardown_pipewire() outside mutex_ to avoid deadlock with PW callbacks.
          teardown_pipewire();
          return -1;
        }

        // Resolve monitor placement relative to all logical monitors.
        std::optional<mutter_vdisplay::display_geometry_t> geometry;
        if (is_physical) {
          geometry = mutter_vdisplay::query_monitor_geometry(active->connector);
        } else {
          for (int attempt = 0; attempt < 20; ++attempt) {
            geometry = mutter_vdisplay::query_virtual_display_geometry(static_cast<uint32_t>(width), static_cast<uint32_t>(height));
            if (geometry) {
              break;
            }
            std::this_thread::sleep_for(std::chrono::milliseconds(50));
          }
        }
        if (geometry) {
          offset_x = geometry->offset_x;
          offset_y = geometry->offset_y;
          env_width = geometry->env_width;
          env_height = geometry->env_height;
          if (is_physical) {
            BOOST_LOG(info) << "Mutter physical monitor "sv << active->connector << " placed at "sv << offset_x << ',' << offset_y
                            << " in desktop "sv << env_width << 'x' << env_height;
          } else {
            BOOST_LOG(info) << "Mutter virtual monitor placed at "sv << offset_x << ',' << offset_y
                            << " in desktop "sv << env_width << 'x' << env_height;
          }
        } else {
          offset_x = 0;
          offset_y = 0;
          env_width = width;
          env_height = height;
          BOOST_LOG(warning) << "Could not query Mutter monitor geometry; assuming origin placement "sv
                             << width << 'x' << height;
        }

        BOOST_LOG(info) << "PipeWire capture ready on node "sv << node_id_
                        << " ("sv << width << 'x' << height << ", VFR max "sv << req_fps << "Hz)"sv;
        return 0;
      }

      capture_e capture(const push_captured_image_cb_t &push_captured_image_cb, const pull_free_image_cb_t &pull_free_image_cb, bool * /*cursor*/) override {
        if (probe_only_) {
          BOOST_LOG(error) << "No active Mutter virtual display session; enable headless_mode or start the Virtual Display app"sv;
          return capture_e::error;
        }

        mutter_vdisplay::set_pre_stop_callback([this]() {
          {
            std::lock_guard<std::mutex> lock(mutex_);
            stop_requested_ = true;
          }
          cv_.notify_all();
          teardown_pipewire();
        });
        auto clear_cb = util::fail_guard([]() {
          mutter_vdisplay::set_pre_stop_callback(nullptr);
        });

        uint64_t last_seq = 0;
        while (true) {
          std::shared_ptr<img_t> img_out;
          std::chrono::steady_clock::time_point frame_ts;
          bool has_frame = false;

          {
            std::unique_lock<std::mutex> lock(mutex_);
            cv_.wait_for(lock, kFrameWaitTimeout, [this, last_seq]() {
              return staging_seq_ != last_seq || stop_requested_ || stream_error_ || stream_ended_ || reinit_requested_;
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
            if (staging_seq_ != last_seq && !staging_buf_.empty()) {
              has_frame = true;
              frame_ts = staging_ts_;
            }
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

          {
            std::lock_guard<std::mutex> lock(mutex_);
            if (reinit_requested_) {
              return capture_e::reinit;
            }
            if (stop_requested_) {
              return capture_e::ok;
            }
            const size_t dst_bytes = static_cast<size_t>(img_out->height) * static_cast<size_t>(img_out->row_pitch);
            const size_t copy_bytes = std::min(dst_bytes, staging_buf_.size());
            std::memcpy(img_out->data, staging_buf_.data(), copy_bytes);
            last_seq = staging_seq_;
          }
          img_out->frame_timestamp = frame_ts;

          if (!push_captured_image_cb(std::move(img_out), true)) {
            return capture_e::ok;
          }
        }
      }

      std::shared_ptr<img_t> alloc_img() override {
        auto img = std::make_shared<pw_img_t>();
        img->width = width;
        img->height = height;
        img->pixel_pitch = 4;
        img->row_pitch = img->pixel_pitch * width;
        img->data = new std::uint8_t[static_cast<size_t>(height) * static_cast<size_t>(img->row_pitch)];
        return img;
      }

      int dummy_img(img_t *img) override {
        if (img && img->data && img->height > 0 && img->row_pitch > 0) {
          std::memset(img->data, 0, static_cast<size_t>(img->height) * static_cast<size_t>(img->row_pitch));
        }
        return 0;
      }

      std::unique_ptr<avcodec_encode_device_t> make_avcodec_encode_device(pix_fmt_e /*pix_fmt*/) override {
#ifdef SUNSHINE_BUILD_VAAPI
        if (mem_type == mem_type_e::vaapi) {
          return va::make_avcodec_encode_device(width, height, false);
        }
#endif
        return std::make_unique<avcodec_encode_device_t>();
      }

      mem_type_e mem_type = mem_type_e::system;
      std::chrono::nanoseconds delay {};

    private:
      static void on_state_changed(void *userdata, pw_stream_state /*old_state*/, pw_stream_state new_state, const char *err_msg) {
        auto *self = static_cast<pw_display_t *>(userdata);
        std::lock_guard<std::mutex> lock(self->mutex_);
        if (new_state == PW_STREAM_STATE_STREAMING) {
          self->ever_streamed_ = true;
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
          self->staging_buf_.resize(frame_bytes);
          self->format_negotiated_ = true;
        }

        // Request SHM (MemFd | MemPtr) buffers cleanly for va_ram_t encoding (ADR-008).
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

        const spa_pod *params[1];
        params[0] = static_cast<const spa_pod *>(spa_pod_builder_pop(&b, &obj_frame));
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
          }
          latest = buf;
        }
        if (!latest) {
          return;
        }

        auto requeue = util::fail_guard([self, latest]() {
          pw_stream_queue_buffer(self->stream_, latest);
        });

        auto *spa_buf = latest->buffer;
        if (!spa_buf || spa_buf->n_datas < 1) {
          return;
        }
        auto &d = spa_buf->datas[0];
        if (!d.data || !d.chunk) {
          return;
        }
        // Mutter's embedded-cursor stream reports cursor-only updates as zero-sized corrupted
        // chunks (no new framebuffer contents), so treat them as a no-op instead of a video frame.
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

        const auto *src_base = static_cast<const uint8_t *>(d.data) + d.chunk->offset;
        const auto now = std::chrono::steady_clock::now();

        std::lock_guard<std::mutex> lock(self->mutex_);
        if (self->staging_buf_.empty() || self->width <= 0 || self->height <= 0) {
          return;
        }
        const size_t src_stride = d.chunk->stride > 0 ? static_cast<size_t>(d.chunk->stride) : 0;
        if (!mutter_pw_frame::copy_complete_frame(
              self->staging_buf_.data(),
              self->staging_buf_.size(),
              src_base,
              d.chunk->size,
              src_stride,
              static_cast<uint32_t>(self->width),
              static_cast<uint32_t>(self->height)
            )) {
          ++self->dropped_frames_;
          if (self->dropped_frames_ == 1 || self->dropped_frames_ % 60 == 0) {
            BOOST_LOG(warning) << "Dropping incomplete PipeWire frame #"sv << self->dropped_frames_
                               << " (chunk size="sv << d.chunk->size << ", stride="sv << d.chunk->stride
                               << ", expected "sv << self->width << 'x' << self->height << ')';
          }
          return;
        }
        self->staging_ts_ = now;
        ++self->staging_seq_;
        self->cv_.notify_one();
      }

      void teardown_pipewire() {
        std::lock_guard<std::mutex> td_lock(teardown_mutex_);
        if (torn_down_) {
          return;
        }
        torn_down_ = true;

        if (loop_) {
          pw_thread_loop_lock(loop_);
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
      std::string stream_error_msg_;

      std::vector<uint8_t> staging_buf_;
      std::chrono::steady_clock::time_point staging_ts_;
      uint64_t staging_seq_ = 0;
      uint64_t dropped_frames_ = 0;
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
