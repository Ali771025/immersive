#pragma once
#include <cstdint>

namespace cir::video {

// Minimal NV12 DMABUF plane description.
struct DmabufPlane {
  int fd = -1;          // duplicated FD (caller owns and must close)
  uint32_t offset = 0;  // byte offset from dmabuf base
  uint32_t stride = 0;  // bytes per row
};

struct DmabufFrame {
  int width = 0;
  int height = 0;

  // NV12 => 2 planes
  DmabufPlane plane0;   // Y
  DmabufPlane plane1;   // UV
  uint64_t pts_ns = 0;  // timestamp if available

  // Phase 7: DRM format modifier support for non-linear dmabuf layouts.
  // 0 typically corresponds to DRM_FORMAT_MOD_LINEAR.
  bool has_drm_modifier = false;
  uint64_t drm_modifier = 0;

  // Internal: if produced from GStreamer, we keep the GstSample alive to
  // prevent the buffer pool from reusing the dmabuf while the GPU is sampling.
  // (Opaque pointer to avoid exposing GStreamer types in the public header.)
  void* gst_sample = nullptr;

  ~DmabufFrame();
};

} // namespace cir::video
