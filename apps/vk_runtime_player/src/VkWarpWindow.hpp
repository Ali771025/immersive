#pragma once
#include <QVulkanWindow>
#include <memory>
#include <string>
#include <optional>
#include <filesystem>

#include <cir/Types.hpp>
#include <cir/ProjectIO.hpp>
#include <cir/MeshIO.hpp>
#include <cir/video/GstDmabufSource.hpp>
#include <cir/Log.hpp>

namespace runtime_vk {

// QVulkanWindow implementation that renders the warped/blended view.
// Renderer uses:
// - VK_EXT_external_memory_dma_buf (DMABUF import)
// - VK_KHR_sampler_ycbcr_conversion (NV12 sampling)
// - swapchain from QVulkanWindow
class VkWarpWindow : public QVulkanWindow {
  Q_OBJECT
public:
  VkWarpWindow();
  ~VkWarpWindow() override;

  void setProjectDir(const std::filesystem::path& dir);
  void setSharedDmabufSource(const std::shared_ptr<cir::video::GstDmabufSource>& src);
  void setChannelIndex(int idx);
  bool startVideoDmabuf(const std::string& pipeline, std::string* err_out=nullptr);
  void stopVideo();
  std::shared_ptr<cir::video::DmabufFrame> latestVideoFrame() const;
  void logLine(cir::LogLevel level, const std::string& msg) const;

  QVulkanWindowRenderer* createRenderer() override;

  const std::optional<std::filesystem::path>& projectDir() const { return m_projectDir; }
  const cir::Project& project() const { return m_project; }
  const cir::Mesh& mesh() const { return m_mesh; }

private:
  std::optional<std::filesystem::path> m_projectDir;
  cir::Project m_project{};
  cir::Mesh m_mesh{};
  std::shared_ptr<cir::video::GstDmabufSource> m_source;
  int m_channelIndex = 0;
  bool m_ownsSource = true;
  std::shared_ptr<cir::RotatingLog> m_log;
};

} // namespace runtime_vk
