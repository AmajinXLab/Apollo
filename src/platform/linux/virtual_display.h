/**
 * @file src/platform/linux/virtual_display.h
 * @brief GNOME Mutter ScreenCast virtual display coordinator (sd-bus).
 */
#pragma once

#include <cstdint>
#include <functional>
#include <optional>
#include <string>
#include <string_view>

namespace platf::mutter_vdisplay {
  inline constexpr std::string_view display_name_prefix = "mutter-pw:";

  enum class session_kind_e {
    virtual_display,
    physical_monitor,
  };

  struct session_info_t {
    uint64_t session_id = 0;
    uint32_t node_id = 0;
    uint32_t width = 0;
    uint32_t height = 0;
    uint32_t fps = 0;
    session_kind_e kind = session_kind_e::virtual_display;
    std::string connector;
    std::string display_name;
    std::string session_path;
    std::string stream_path;
  };

  struct display_geometry_t {
    int offset_x = 0;
    int offset_y = 0;
    int env_width = 0;
    int env_height = 0;
    int logical_width = 0;
    int logical_height = 0;
    double scale = 1.0;
  };

  struct physical_monitor_info_t {
    std::string connector;
    uint32_t width = 0;
    uint32_t height = 0;
    display_geometry_t geometry;
  };

  /**
   * @brief Check if GNOME Mutter ScreenCast Version >= 4 is reachable on the user session bus.
   */
  bool is_available();

  /**
   * @brief Create a single active Mutter RecordVirtual session (cursor-mode = 1, embedded).
   * @return Session metadata containing the PipeWire node_id, or std::nullopt on failure/conflict.
   */
  std::optional<session_info_t> create_virtual_display(uint32_t width, uint32_t height, uint32_t fps_hz);

  /**
   * @brief Create a single active Mutter RecordMonitor session for a physical monitor (cursor-mode = 1, embedded).
   * @return Session metadata containing the PipeWire node_id, or std::nullopt on failure/conflict.
   */
  std::optional<session_info_t> create_monitor_capture(const std::string &connector, uint32_t width, uint32_t height, uint32_t fps_hz);

  /**
   * @brief Invoke pre-stop callback (disconnect PipeWire) then call Mutter Session.Stop().
   * @param expected_session_id When non-zero, only destroy the session if its ID matches.
   * @return true if an active session was torn down.
   */
  bool destroy_virtual_display(uint64_t expected_session_id = 0);

  /**
   * @brief Query Mutter DisplayConfig for the primary physical monitor (excluding Meta-* virtual monitors).
   * @return Connector name, current physical mode dimensions, and desktop geometry, or std::nullopt when no physical monitor is active.
   */
  std::optional<physical_monitor_info_t> query_primary_physical_monitor();

  /**
   * @brief Query Mutter DisplayConfig for a specific monitor connector's logical geometry.
   */
  std::optional<display_geometry_t> query_monitor_geometry(const std::string &connector);

  /**
   * @brief Query Mutter DisplayConfig for the active virtual monitor (Meta-*) geometry.
   * @return Logical offset and full desktop dimensions, or std::nullopt when unavailable.
   */
  std::optional<display_geometry_t> query_virtual_display_geometry(uint32_t virtual_width, uint32_t virtual_height);

  /**
   * @brief Return metadata for the currently active virtual display session, if any.
   */
  std::optional<session_info_t> active_session();

  /**
   * @brief Register a hook called immediately before Mutter Session.Stop() during teardown.
   * @return Non-zero ownership token to pass to clear_pre_stop_callback().
   */
  uint64_t set_pre_stop_callback(std::function<void()> cb);

  /**
   * @brief Clear the pre-stop callback only if the provided token matches the current registration.
   */
  void clear_pre_stop_callback(uint64_t token);

  /**
   * @brief Flag the active Mutter session to fall back from DMA-BUF to SHM on reinit.
   * @return true if an active session was flagged, false if no session is active.
   */
  bool request_shm_fallback();

  /**
   * @brief Return true if the active Mutter session has been flagged for SHM fallback.
   */
  bool is_shm_fallback_requested();
}  // namespace platf::mutter_vdisplay
