#pragma once
#include <cstdint>
#include <vector>
#include <memory>

namespace cir::video {

enum class VideoPixelFormat {
  RGBA8 = 0,
  RGBA16 = 1
};

// For Phase 4 (step 1): we deliver RGBA frames in system memory.
// Later (step 2): add a DMABUF/EGLImage path to avoid CPU copies.
struct VideoFrame {
  int width = 0;
  int height = 0;
  int bytes_per_row = 0; // stride in bytes for the stored format

  VideoPixelFormat format = VideoPixelFormat::RGBA8;

  // RGBA8 data (used when format == RGBA8)
  std::vector<uint8_t> rgba;

  // RGBA16 data (used when format == RGBA16). Channels are unsigned normalized.
  std::vector<uint16_t> rgba16;

  uint64_t pts_ns = 0;   // best-effort timestamp
};

using VideoFramePtr = std::shared_ptr<const VideoFrame>;

} // namespace cir::video
