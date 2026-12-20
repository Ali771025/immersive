#pragma once
#include <memory>
#include <mutex>
#include <string>

#include <cir/video/DmabufFrame.hpp>

namespace cir::video {

// GStreamer source that outputs NV12 frames backed by Linux DMABUF.
// This is the recommended input for Vulkan (VK_EXT_external_memory_dma_buf).
class GstDmabufSource {
public:
  GstDmabufSource();
  ~GstDmabufSource();

  bool Start(const std::string& pipeline, std::string* err_out = nullptr);
  void Stop();
  bool IsRunning() const;

  uint64_t FramesReceived() const;
  bool PopLastError(std::string* out);
  bool PopLastWarning(std::string* out);

  std::shared_ptr<DmabufFrame> LatestFrame() const;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

} // namespace cir::video
