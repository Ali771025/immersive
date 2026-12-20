#include "VkWarpWindow.hpp"
#include "VkWarpRenderer.hpp"

#include <QDebug>

namespace runtime_vk {

VkWarpWindow::VkWarpWindow() : QVulkanWindow() {
  // Request vsync by default
  setPreferredColorFormats({ VK_FORMAT_B8G8R8A8_UNORM, VK_FORMAT_R8G8B8A8_UNORM });
  m_log = std::make_shared<cir::RotatingLog>();
}

VkWarpWindow::~VkWarpWindow() = default;

void VkWarpWindow::setProjectDir(const std::filesystem::path& dir) {
  m_projectDir = dir;
  if (m_log) {
    const auto logPath = dir / "logs" / "vk_runtime_player.log";
    m_log->Open(logPath, 5 * 1024 * 1024, 3);
    logLine(cir::LogLevel::Info, "log started: " + logPath.string());
  }
  try {
    m_project = cir::ProjectIO::LoadFromDir(dir);
    if (!m_project.channels.empty()) {
      const auto& ch0 = m_project.channels[0];
      const auto meshPath = dir / ch0.mesh.path;
      if (std::filesystem::exists(meshPath)) {
        m_mesh = cir::MeshIO::Load(meshPath);
      }
    }
  } catch (const std::exception& e) {
    qWarning() << "Failed to load project:" << e.what();
  }
}

void VkWarpWindow::logLine(cir::LogLevel level, const std::string& msg) const {
  if (m_log) m_log->Write(level, msg);
}



void VkWarpWindow::setSharedDmabufSource(const std::shared_ptr<cir::video::GstDmabufSource>& src) {
  if (src) {
    m_source = src;
    m_ownsSource = false;
  }
}

void VkWarpWindow::setChannelIndex(int idx) {
  m_channelIndex = idx;
}

bool VkWarpWindow::startVideoDmabuf(const std::string& pipeline, std::string* err_out) {
  if (!m_source) {
    m_source = std::make_shared<cir::video::GstDmabufSource>();
    m_ownsSource = true;
  }
  if (!m_ownsSource) {
    // Shared source should be started externally.
    return true;
  }
  return m_source->Start(pipeline, err_out);
}

void VkWarpWindow::stopVideo() {
  if (m_ownsSource && m_source) {
    m_source->Stop();
  }
}

std::shared_ptr<cir::video::DmabufFrame> VkWarpWindow::latestVideoFrame() const {
  if (!m_source) return nullptr;
  std::string msg;
  while (m_source->PopLastError(&msg)) {
    logLine(cir::LogLevel::Error, "GStreamer: " + msg);
  }
  while (m_source->PopLastWarning(&msg)) {
    logLine(cir::LogLevel::Warning, "GStreamer: " + msg);
  }
  return m_source->LatestFrame();
}

QVulkanWindowRenderer* VkWarpWindow::createRenderer() {
  return new VkWarpRenderer(this);
}

} // namespace runtime_vk
