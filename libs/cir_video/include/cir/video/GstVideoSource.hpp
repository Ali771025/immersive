#pragma once
#include <string>
#include <mutex>
#include <atomic>
#include <memory>
#include "cir/video/VideoFrame.hpp"

namespace cir::video {

class GstVideoSource {
public:
  GstVideoSource();
  ~GstVideoSource();

  // pipelineDesc must end in an appsink named "sink".
  bool Start(const std::string& pipelineDesc, std::string* outError = nullptr);
  void Stop();

  bool IsRunning() const { return m_running.load(); }
  uint64_t FramesReceived() const { return m_framesReceived.load(); }

  struct StreamStats {
    uint64_t frames_received = 0;
    uint64_t frames_dropped = 0;
    double last_latency_ms = 0.0;
    double avg_latency_ms = 0.0;
  };

  StreamStats GetStats() const;
  bool PopLastError(std::string* out);
  bool PopLastWarning(std::string* out);

  // Returns the latest frame (shared_ptr copy). May return null if none yet.
  VideoFramePtr LatestFrame() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;

  std::atomic<bool> m_running{false};
  std::atomic<uint64_t> m_framesReceived{0};
};

} // namespace cir::video
