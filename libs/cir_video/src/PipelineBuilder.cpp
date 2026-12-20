#include "cir/video/PipelineBuilder.hpp"
#include <gst/gst.h>
#include <sstream>

namespace cir::video {

static std::string Quote(const std::string& s) {
  // Very simple quoting for paths/URIs with spaces
  std::string out = "\"";
  for (char c : s) {
    if (c == '"' || c == '\\') out += '\\';
    out += c;
  }
  out += "\"";
  return out;
}

static std::string AppsinkTail(const char* format, bool sync = false) {
  return std::string(" ! video/x-raw,format=") + format +
         " ! appsink name=sink max-buffers=1 drop=true sync=" + (sync ? "true" : "false");
}

static std::string EnsureFileUri(const std::string& p) {
  if (p.empty() || gst_uri_is_valid(p.c_str())) return p;
  gchar* uri = gst_filename_to_uri(p.c_str(), nullptr);
  if (!uri) return {};
  std::string result(uri);
  g_free(uri);
  return result;
}

static bool IsAllDigits(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
  }
  return true;
}

static std::string V4l2DevicePath(const std::string& s) {
  if (s.empty()) return "/dev/video0";
  if (s.rfind("/dev/video", 0) == 0) return s;
  if (IsAllDigits(s)) return "/dev/video" + s;
  return s;
}

std::string BuildPipeline(const SourceConfig& cfg) {
  std::ostringstream ss;
  const char* cpuFormat = cfg.prefer_hdr ? "RGBA64_LE" : "RGBx";

  switch (cfg.type) {
    case SourceType::RTSP: {
      if (cfg.prefer_nvidia && !cfg.prefer_hdr) {
        // Common Jetson accelerated path for H264 RTSP.
        // If stream is H265 or different, use Custom or disable prefer_nvidia.
        ss << "rtspsrc location=" << Quote(cfg.uri_or_path)
           << " latency=" << cfg.rtsp_latency_ms
           << " ! rtph264depay ! h264parse ! nvv4l2decoder ! nvvidconv"
           << AppsinkTail("RGBA");
      } else {
        ss << "uridecodebin name=cir_uri_decoder uri=" << Quote(cfg.uri_or_path)
           << " caps=video/x-raw expose-all-streams=false force-sw-decoders=true"
           << " ! videoconvert" << AppsinkTail(cpuFormat);
      }
      break;
    }
    case SourceType::CSI: {
      // CSI camera (Jetson) via nvarguscamerasrc
      ss << "nvarguscamerasrc ! video/x-raw(memory:NVMM),width=" << cfg.width
         << ",height=" << cfg.height << ",framerate=" << cfg.fps << "/1"
         << " ! nvvidconv" << AppsinkTail("RGBA");
      break;
    }
    case SourceType::USB: {
      const std::string dev = V4l2DevicePath(cfg.uri_or_path);
      ss << "v4l2src device=" << Quote(dev)
         << " do-timestamp=true"
         << " ! videoconvert ! videoscale ! videorate"
         << " ! video/x-raw,width=" << cfg.width << ",height=" << cfg.height
         << ",framerate=" << cfg.fps << "/1"
         << " ! videoconvert" << AppsinkTail(cpuFormat);
      break;
    }
    case SourceType::File: {
      const std::string uri = EnsureFileUri(cfg.uri_or_path);
      if (uri.empty()) return {};
      ss << "uridecodebin name=cir_uri_decoder uri=" << Quote(uri) << " expose-all-streams=false";
      if (cfg.prefer_nvidia && !cfg.prefer_hdr) {
        ss << " caps=\"video/x-raw(ANY)\" ! nvvidconv" << AppsinkTail("RGBA", true);
      } else {
        ss << " caps=video/x-raw force-sw-decoders=true ! videoconvert" << AppsinkTail(cpuFormat, true);
      }
      break;
    }
    case SourceType::Custom: {
      ss << cfg.custom_pipeline;
      // Ensure user provided tail. We won't append to avoid breaking custom graphs.
      break;
    }
    case SourceType::TestPattern:
    default: {
      // No pipeline; runtime uses internal test pattern.
      ss << "";
      break;
    }
  }

  return ss.str();
}

} // namespace cir::video

namespace cir::video {

std::string BuildPipelineNv12Dmabuf(const SourceConfig& cfg) {
  // NOTE: This is a "best effort" builder. Many platforms require a custom pipeline
  // to guarantee DMABUF export (memory:DMABuf).
  auto appsink = "appsink name=appsink emit-signals=true sync=false max-buffers=2 drop=true";

  if (cfg.type == SourceType::Custom) {
    return cfg.custom_pipeline;
  }

  if (cfg.type == SourceType::CSI) {
    // Jetson NV pipeline (NVMM -> DMABUF)
    std::ostringstream ss;
    ss << "nvarguscamerasrc ! video/x-raw(memory:NVMM),width=" << cfg.width
       << ",height=" << cfg.height << ",framerate=" << cfg.fps << "/1,format=NV12 "
       << "! nvvidconv ! video/x-raw(memory:DMABuf),format=NV12 "
       << "! " << appsink;
    return ss.str();
  }

  if (cfg.type == SourceType::USB) {
    // Best effort. Some V4L2 devices can export dmabuf directly (io-mode=dmabuf)
    // but this is driver-dependent.
    std::ostringstream ss;
    const std::string dev = V4l2DevicePath(cfg.uri_or_path);
    ss << "v4l2src device=" << dev
       << " io-mode=dmabuf ! video/x-raw,width=" << cfg.width
       << ",height=" << cfg.height << ",framerate=" << cfg.fps << "/1,format=NV12 "
       << "! " << appsink;
    return ss.str();
  }

  if (cfg.type == SourceType::RTSP) {
    // RTSP decode usually lands in system memory. Use custom pipeline for dmabuf.
    std::ostringstream ss;
    ss << "uridecodebin uri=" << cfg.uri_or_path
       << " ! videoconvert ! video/x-raw,format=NV12 ! "
       << appsink;
    return ss.str();
  }

  return cfg.custom_pipeline;
}

} // namespace cir::video
