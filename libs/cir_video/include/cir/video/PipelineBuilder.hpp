#pragma once
#include <string>

namespace cir::video {

enum class SourceType {
  TestPattern = 0,
  RTSP = 1,
  CSI = 2,
  USB = 3,
  File = 4,
  Custom = 5
};

struct SourceConfig {
  SourceType type = SourceType::TestPattern;

  // For RTSP: rtsp://...
  // For File: /path/to/file or file:///... (we convert to uri)
  // For USB: /dev/video0
  // For Custom: full pipeline
  std::string uri_or_path;
  std::string custom_pipeline;

  // For cameras
  int width = 1280;
  int height = 720;
  int fps = 30;

  // RTSP tuning
  int rtsp_latency_ms = 50;

  // Try to prefer NVIDIA accelerated elements on Jetson
  bool prefer_nvidia = true;

  // Request RGBA64 (10/12/16-bit) through the pipeline when available.
  // If unsupported, pipelines should fall back to RGBA8.
  bool prefer_hdr = false;
};

// Builds a pipeline with an appsink named "sink". File playback uses the stream clock.
std::string BuildPipeline(const SourceConfig& cfg);

// Like BuildPipeline(), but tries to keep NV12 in DMABUF memory for Vulkan import.
// Note: depending on your platform, you may still need a custom pipeline.
std::string BuildPipelineNv12Dmabuf(const SourceConfig& cfg);

} // namespace cir::video
