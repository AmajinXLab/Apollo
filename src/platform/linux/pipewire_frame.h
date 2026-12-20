/**
 * @file src/platform/linux/pipewire_frame.h
 * @brief Pure frame layout validation and staging copy helpers for the PipeWire backend.
 */
#pragma once

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <limits>

namespace platf::mutter_pw_frame {
  constexpr uint32_t max_dimension = 16384;
  constexpr size_t max_frame_bytes = 512u * 1024u * 1024u;

  /**
   * @brief Validate negotiated BGRx/BGRA dimensions and compute packed layout.
   * @return false when dimensions are zero/out of range or overflow SPA 32-bit size fields.
   */
  inline bool compute_layout(uint32_t width, uint32_t height, size_t &stride, size_t &frame_bytes) noexcept {
    if (width < 2 || height < 2 || width > max_dimension || height > max_dimension) {
      return false;
    }
    const uint64_t stride64 = static_cast<uint64_t>(width) * 4u;
    const uint64_t bytes64 = stride64 * static_cast<uint64_t>(height);
    if (stride64 > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) ||
        bytes64 > static_cast<uint64_t>(std::numeric_limits<int32_t>::max()) ||
        bytes64 > static_cast<uint64_t>(max_frame_bytes)) {
      return false;
    }
    stride = static_cast<size_t>(stride64);
    frame_bytes = static_cast<size_t>(bytes64);
    return true;
  }

  /**
   * @brief Copy a complete PipeWire buffer into the packed staging buffer.
   *
   * Supports exact and padded positive source strides. Returns false without writing a
   * partial frame when the source stride/size cannot cover every output row.
   */
  inline bool copy_complete_frame(
    uint8_t *dst,
    size_t dst_size,
    const uint8_t *src,
    size_t src_size,
    size_t src_stride,
    uint32_t width,
    uint32_t height
  ) noexcept {
    size_t dst_stride = 0;
    size_t frame_bytes = 0;
    if (!compute_layout(width, height, dst_stride, frame_bytes)) {
      return false;
    }
    if (!dst || !src || dst_size < frame_bytes) {
      return false;
    }
    if (src_stride == 0) {
      src_stride = dst_stride;
    }
    if (src_stride < dst_stride) {
      return false;
    }
    if (height > 1 && src_stride > (std::numeric_limits<size_t>::max() - dst_stride) / (height - 1)) {
      return false;
    }
    const size_t required = (height > 1 ? static_cast<size_t>(height - 1) * src_stride : 0) + dst_stride;
    if (src_size < required) {
      return false;
    }
    if (src_stride == dst_stride) {
      std::memcpy(dst, src, frame_bytes);
      return true;
    }
    for (uint32_t y = 0; y < height; ++y) {
      std::memcpy(
        dst + static_cast<size_t>(y) * dst_stride,
        src + static_cast<size_t>(y) * src_stride,
        dst_stride
      );
    }
    return true;
  }
}  // namespace platf::mutter_pw_frame
