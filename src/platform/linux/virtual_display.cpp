/**
 * @file src/platform/linux/virtual_display.cpp
 * @brief GNOME Mutter ScreenCast virtual display coordinator using sd-bus (ADR-003, ADR-007).
 */

#include "virtual_display.h"
#include "pipewire_frame.h"

#include <chrono>
#include <cstring>
#include <mutex>

#include <systemd/sd-bus.h>

#include "src/logging.h"

using namespace std::literals;

namespace platf::mutter_vdisplay {
  namespace {
    constexpr const char *kScreenCastService = "org.gnome.Mutter.ScreenCast";
    constexpr const char *kScreenCastPath = "/org/gnome/Mutter/ScreenCast";
    constexpr const char *kScreenCastIface = "org.gnome.Mutter.ScreenCast";
    constexpr const char *kSessionIface = "org.gnome.Mutter.ScreenCast.Session";
    constexpr const char *kStreamIface = "org.gnome.Mutter.ScreenCast.Stream";
    constexpr uint32_t kCursorModeEmbedded = 1;
    constexpr int32_t kMinScreenCastVersion = 4;
    constexpr auto kStreamAddedTimeout = std::chrono::seconds(5);

    struct signal_wait_ctx_t {
      uint32_t node_id = 0;
      bool received = false;
    };

    int on_pipewire_stream_added(sd_bus_message *msg, void *userdata, sd_bus_error * /*ret_error*/) {
      auto *ctx = static_cast<signal_wait_ctx_t *>(userdata);
      uint32_t node_id = 0;
      int r = sd_bus_message_read(msg, "u", &node_id);
      if (r < 0) {
        BOOST_LOG(error) << "Failed to parse PipeWireStreamAdded signal: "sv << std::strerror(-r);
        return r;
      }
      ctx->node_id = node_id;
      ctx->received = true;
      return 0;
    }

    int call_session_stop(sd_bus *bus, const std::string &session_path) {
      if (!bus || session_path.empty()) {
        return 0;
      }
      sd_bus_error bus_error = SD_BUS_ERROR_NULL;
      sd_bus_message *reply = nullptr;
      int r = sd_bus_call_method(
        bus,
        kScreenCastService,
        session_path.c_str(),
        kSessionIface,
        "Stop",
        &bus_error,
        &reply,
        ""
      );
      if (r < 0) {
        BOOST_LOG(warning) << "Mutter Session.Stop() failed for "sv << session_path << ": "sv
                           << (bus_error.message ? bus_error.message : std::strerror(-r));
      }
      sd_bus_message_unref(reply);
      sd_bus_error_free(&bus_error);
      return r;
    }

    int append_dict_u32(sd_bus_message *m, const char *key, uint32_t value) {
      int r = sd_bus_message_open_container(m, 'e', "sv");
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_append(m, "s", key);
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_open_container(m, 'v', "u");
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_append(m, "u", value);
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_close_container(m);
      if (r < 0) {
        return r;
      }
      return sd_bus_message_close_container(m);
    }

    int append_dict_bool(sd_bus_message *m, const char *key, int value) {
      int r = sd_bus_message_open_container(m, 'e', "sv");
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_append(m, "s", key);
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_open_container(m, 'v', "b");
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_append(m, "b", value ? 1 : 0);
      if (r < 0) {
        return r;
      }
      r = sd_bus_message_close_container(m);
      if (r < 0) {
        return r;
      }
      return sd_bus_message_close_container(m);
    }

    class coordinator_t {
    public:
      ~coordinator_t() {
        destroy();
      }

      bool is_available() const {
        sd_bus *bus = nullptr;
        int r = sd_bus_open_user(&bus);
        if (r < 0) {
          return false;
        }
        sd_bus_error bus_error = SD_BUS_ERROR_NULL;
        int32_t version = 0;
        r = sd_bus_get_property_trivial(
          bus,
          kScreenCastService,
          kScreenCastPath,
          kScreenCastIface,
          "Version",
          &bus_error,
          'i',
          &version
        );
        sd_bus_error_free(&bus_error);
        sd_bus_flush_close_unref(bus);
        return r >= 0 && version >= kMinScreenCastVersion;
      }

      std::optional<session_info_t> create(uint32_t width, uint32_t height, uint32_t fps_hz) {
        size_t layout_stride = 0;
        size_t layout_bytes = 0;
        if (fps_hz == 0 || fps_hz > 1000 || !mutter_pw_frame::compute_layout(width, height, layout_stride, layout_bytes)) {
          BOOST_LOG(error) << "Rejecting invalid Mutter virtual display request "sv << width << 'x' << height
                           << '@' << fps_hz << "Hz (max dimension "sv << mutter_pw_frame::max_dimension
                           << "px, max frame "sv << (mutter_pw_frame::max_frame_bytes >> 20) << "MiB)"sv;
          return std::nullopt;
        }
        std::lock_guard<std::mutex> lock(mutex_);
        if (active_) {
          BOOST_LOG(warning) << "Mutter virtual display session already active (node_id="sv
                             << info_.node_id << "); rejecting concurrent virtual display request"sv;
          return std::nullopt;
        }

        sd_bus *bus = nullptr;
        sd_bus_slot *slot = nullptr;
        sd_bus_error bus_error = SD_BUS_ERROR_NULL;
        sd_bus_message *call_msg = nullptr;
        sd_bus_message *reply_msg = nullptr;
        std::string session_path;
        std::string stream_path;
        signal_wait_ctx_t wait_ctx;

        auto cleanup_failed = [&]() {
          if (slot) {
            sd_bus_slot_unref(slot);
            slot = nullptr;
          }
          if (bus && !session_path.empty()) {
            call_session_stop(bus, session_path);
          }
          sd_bus_message_unref(call_msg);
          call_msg = nullptr;
          sd_bus_message_unref(reply_msg);
          reply_msg = nullptr;
          sd_bus_error_free(&bus_error);
          if (bus) {
            sd_bus_flush_close_unref(bus);
            bus = nullptr;
          }
        };

        int r = sd_bus_open_user(&bus);
        if (r < 0) {
          BOOST_LOG(error) << "Failed to open user D-Bus session for Mutter ScreenCast: "sv << std::strerror(-r);
          cleanup_failed();
          return std::nullopt;
        }

        // 1. CreateSession(a{sv} {}) -> o session_path
        r = sd_bus_message_new_method_call(bus, &call_msg, kScreenCastService, kScreenCastPath, kScreenCastIface, "CreateSession");
        if (r >= 0) {
          r = sd_bus_message_open_container(call_msg, 'a', "{sv}");
        }
        if (r >= 0) {
          r = sd_bus_message_close_container(call_msg);
        }
        if (r >= 0) {
          r = sd_bus_call(bus, call_msg, 0, &bus_error, &reply_msg);
        }
        if (r < 0) {
          BOOST_LOG(error) << "Mutter CreateSession failed: "sv
                           << (bus_error.message ? bus_error.message : std::strerror(-r));
          cleanup_failed();
          return std::nullopt;
        }

        const char *session_path_c = nullptr;
        r = sd_bus_message_read(reply_msg, "o", &session_path_c);
        if (r < 0 || !session_path_c) {
          BOOST_LOG(error) << "Failed to read Mutter session_path: "sv << std::strerror(r < 0 ? -r : EINVAL);
          cleanup_failed();
          return std::nullopt;
        }
        session_path = session_path_c;
        sd_bus_message_unref(call_msg);
        call_msg = nullptr;
        sd_bus_message_unref(reply_msg);
        reply_msg = nullptr;
        sd_bus_error_free(&bus_error);

        // 2. RecordVirtual({cursor-mode: u(1), is-platform: b(false)}) -> o stream_path
        r = sd_bus_message_new_method_call(bus, &call_msg, kScreenCastService, session_path.c_str(), kSessionIface, "RecordVirtual");
        if (r >= 0) {
          r = sd_bus_message_open_container(call_msg, 'a', "{sv}");
        }
        if (r >= 0) {
          r = append_dict_u32(call_msg, "cursor-mode", kCursorModeEmbedded);
        }
        if (r >= 0) {
          r = append_dict_bool(call_msg, "is-platform", 0);
        }
        if (r >= 0) {
          r = sd_bus_message_close_container(call_msg);
        }
        if (r >= 0) {
          r = sd_bus_call(bus, call_msg, 0, &bus_error, &reply_msg);
        }
        if (r < 0) {
          BOOST_LOG(error) << "Mutter RecordVirtual failed: "sv
                           << (bus_error.message ? bus_error.message : std::strerror(-r));
          cleanup_failed();
          return std::nullopt;
        }

        const char *stream_path_c = nullptr;
        r = sd_bus_message_read(reply_msg, "o", &stream_path_c);
        if (r < 0 || !stream_path_c) {
          BOOST_LOG(error) << "Failed to read Mutter stream_path: "sv << std::strerror(r < 0 ? -r : EINVAL);
          cleanup_failed();
          return std::nullopt;
        }
        stream_path = stream_path_c;
        sd_bus_message_unref(call_msg);
        call_msg = nullptr;
        sd_bus_message_unref(reply_msg);
        reply_msg = nullptr;
        sd_bus_error_free(&bus_error);

        // 3. Subscribe to PipeWireStreamAdded before Start() to avoid signal races.
        r = sd_bus_match_signal(
          bus,
          &slot,
          kScreenCastService,
          stream_path.c_str(),
          kStreamIface,
          "PipeWireStreamAdded",
          on_pipewire_stream_added,
          &wait_ctx
        );
        if (r < 0) {
          BOOST_LOG(error) << "Failed to subscribe to PipeWireStreamAdded: "sv << std::strerror(-r);
          cleanup_failed();
          return std::nullopt;
        }

        // 4. Start()
        r = sd_bus_call_method(
          bus,
          kScreenCastService,
          session_path.c_str(),
          kSessionIface,
          "Start",
          &bus_error,
          &reply_msg,
          ""
        );
        if (r < 0) {
          BOOST_LOG(error) << "Mutter Session.Start() failed: "sv
                           << (bus_error.message ? bus_error.message : std::strerror(-r));
          cleanup_failed();
          return std::nullopt;
        }
        sd_bus_message_unref(reply_msg);
        reply_msg = nullptr;
        sd_bus_error_free(&bus_error);

        // 5. Wait up to 5 seconds for PipeWireStreamAdded(u node_id).
        const auto deadline = std::chrono::steady_clock::now() + kStreamAddedTimeout;
        while (!wait_ctx.received) {
          r = sd_bus_process(bus, nullptr);
          if (r < 0) {
            BOOST_LOG(error) << "sd_bus_process failed while waiting for PipeWireStreamAdded: "sv << std::strerror(-r);
            cleanup_failed();
            return std::nullopt;
          }
          if (r > 0 || wait_ctx.received) {
            continue;
          }
          const auto now = std::chrono::steady_clock::now();
          if (now >= deadline) {
            BOOST_LOG(error) << "Timed out waiting for Mutter PipeWireStreamAdded signal"sv;
            cleanup_failed();
            return std::nullopt;
          }
          const auto remaining_us = static_cast<uint64_t>(
            std::chrono::duration_cast<std::chrono::microseconds>(deadline - now).count()
          );
          r = sd_bus_wait(bus, remaining_us);
          if (r < 0 && r != -EINTR) {
            BOOST_LOG(error) << "sd_bus_wait failed while waiting for PipeWireStreamAdded: "sv << std::strerror(-r);
            cleanup_failed();
            return std::nullopt;
          }
        }

        if (wait_ctx.node_id == 0) {
          BOOST_LOG(error) << "Mutter returned invalid PipeWire node_id=0"sv;
          cleanup_failed();
          return std::nullopt;
        }

        // Release temporary stack-pointer signal slot; persistent bus connection keeps Meta-0 alive.
        sd_bus_slot_unref(slot);
        slot = nullptr;

        bus_ = bus;
        info_ = session_info_t {
          .node_id = wait_ctx.node_id,
          .width = width,
          .height = height,
          .fps = fps_hz,
          .display_name = std::string(display_name_prefix) + std::to_string(wait_ctx.node_id),
          .session_path = std::move(session_path),
          .stream_path = std::move(stream_path),
        };
        active_ = true;

        BOOST_LOG(info) << "Mutter virtual display created: "sv << info_.display_name
                        << " (requested "sv << width << 'x' << height << '@' << fps_hz << "Hz)"sv;
        return info_;
      }

      bool destroy() {
        std::function<void()> pre_stop;
        {
          std::lock_guard<std::mutex> lock(mutex_);
          if (!active_) {
            return false;
          }
          pre_stop = pre_stop_cb_;
        }

        // Invoke PipeWire teardown outside mutex_ to avoid lock inversion with active_session().
        if (pre_stop) {
          pre_stop();
        }

        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_) {
          return false;
        }

        call_session_stop(bus_, info_.session_path);
        if (slot_) {
          sd_bus_slot_unref(slot_);
          slot_ = nullptr;
        }
        if (bus_) {
          sd_bus_flush_close_unref(bus_);
          bus_ = nullptr;
        }

        BOOST_LOG(info) << "Mutter virtual display destroyed: "sv << info_.display_name;
        info_ = {};
        active_ = false;
        return true;
      }

      std::optional<session_info_t> active() const {
        std::lock_guard<std::mutex> lock(mutex_);
        if (!active_) {
          return std::nullopt;
        }
        return info_;
      }

      void set_pre_stop_callback(std::function<void()> cb) {
        std::lock_guard<std::mutex> lock(mutex_);
        pre_stop_cb_ = std::move(cb);
      }

    private:
      mutable std::mutex mutex_;
      sd_bus *bus_ = nullptr;
      sd_bus_slot *slot_ = nullptr;
      session_info_t info_;
      bool active_ = false;
      std::function<void()> pre_stop_cb_;
    };

    coordinator_t &coordinator() {
      static coordinator_t instance;
      return instance;
    }
  }  // namespace

  bool is_available() {
    return coordinator().is_available();
  }

  std::optional<session_info_t> create_virtual_display(uint32_t width, uint32_t height, uint32_t fps_hz) {
    return coordinator().create(width, height, fps_hz);
  }

  bool destroy_virtual_display() {
    return coordinator().destroy();
  }

  std::optional<session_info_t> active_session() {
    return coordinator().active();
  }

  void set_pre_stop_callback(std::function<void()> cb) {
    coordinator().set_pre_stop_callback(std::move(cb));
  }
}  // namespace platf::mutter_vdisplay
