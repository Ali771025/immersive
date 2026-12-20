#include "ChannelOutputWindow.hpp"
#include "WarpView.hpp"

#include <QGuiApplication>
#include <QScreen>
#include <QCloseEvent>

#include <cir/MeshIO.hpp>

namespace runtime_player {

static WarpView::BlendMode toBlendMode(const std::string& m) {
  if (m == "multiband") return WarpView::BlendMode::MultiBand;
  if (m == "poisson") return WarpView::BlendMode::Poisson;
  return WarpView::BlendMode::Simple;
}

static int toAdaptiveMode(const std::string& m) {
  if (m == "edges") return 2;
  if (m == "contrast") return 3;
  return 1;
}

ChannelOutputWindow::ChannelOutputWindow(QWidget* parent) : QMainWindow(parent) {
  m_view = new WarpView(this);
  m_view->setMinimumSize(200, 150);
  setCentralWidget(m_view);

  setWindowTitle("calibration_ir - Output");
  setMinimumSize(220, 180);
}

void ChannelOutputWindow::configure(const std::filesystem::path& projectDir,
                                   const cir::Channel& ch,
                                   const std::shared_ptr<cir::video::GstVideoSource>& video,
                                   float globalBrightness) {
  m_projectDir = projectDir;
  m_channel = ch;
  m_video = video;

  // Load mesh
  if (m_projectDir.has_value() && !ch.mesh.path.empty()) {
    const auto meshPath = (*m_projectDir) / ch.mesh.path;
    if (std::filesystem::exists(meshPath)) {
      try {
        m_view->setMesh(cir::MeshIO::Load(meshPath));
      } catch (...) {
        // ignore
      }
    }
  }

  // Blend mask
  m_view->clearBlendMask();
  m_view->setBlendMode(toBlendMode(ch.blend.mode), ch.blend.mb_low_lod, ch.blend.mb_high_sharpness, ch.blend.poisson_mix);
  if (m_projectDir.has_value() && !ch.blend.path.empty()) {
    const auto blendPath = (*m_projectDir) / ch.blend.path;
    if (std::filesystem::exists(blendPath)) {
      QImage mask(QString::fromStdString(blendPath.string()));
      if (!mask.isNull()) m_view->setBlendMask(mask);
    }
  }
  m_view->setBlendGamma(ch.blend.gamma);

  // Content-adaptive blend map (optional)
  bool adaptiveSet = false;
  if (m_projectDir.has_value() && ch.blend.adaptive.enabled && !ch.blend.adaptive.map_path.empty()) {
    const auto adaptivePath = (*m_projectDir) / ch.blend.adaptive.map_path;
    if (std::filesystem::exists(adaptivePath)) {
      QImage map(QString::fromStdString(adaptivePath.string()));
      if (!map.isNull()) {
        m_view->setContentAdaptiveMap(map, ch.blend.adaptive.strength, toAdaptiveMode(ch.blend.adaptive.mode));
        adaptiveSet = true;
      }
    }
  }
  if (!adaptiveSet) m_view->clearContentAdaptiveMap();

  // Black mask
  m_view->clearBlackMask();
  if (m_projectDir.has_value() && !ch.black.mask_path.empty()) {
    const auto blackPath = (*m_projectDir) / ch.black.mask_path;
    if (std::filesystem::exists(blackPath)) {
      QImage mask(QString::fromStdString(blackPath.string()));
      if (!mask.isNull()) m_view->setBlackMask(mask);
    }
  }
  m_view->setBlackLift(ch.black.lift);
// Photometric gain map (phase 7)
if (m_projectDir.has_value() && ch.photo.enabled && !ch.photo.gain_path.empty()) {
  const auto gainPath = (*m_projectDir) / ch.photo.gain_path;
  if (std::filesystem::exists(gainPath)) {
    QImage gain(QString::fromStdString(gainPath.string()));
    if (!gain.isNull()) {
      m_view->setGainMap(gain, ch.photo.gain_min, ch.photo.gain_max, true);
    }
  }
} else {
  m_view->clearGainMap();
}

// Color correction (phase 7)
if (ch.color.enabled) {
  m_view->setColorCorrection(ch.color.M, ch.color.offset, true);
} else {
  m_view->clearColorCorrection();
}


  // Video
  if (m_video && m_video->IsRunning()) {
    m_view->setVideoSource(m_video);
    m_view->setTestPatternEnabled(false);
  }

  // Global brightness
  m_view->setBrightness(globalBrightness);

  // Enabled
  m_view->setChannelEnabled(true);

  // Placement
  applyOutputBinding(ch.output);

  setWindowTitle(QString("calibration_ir - Output [%1]").arg(QString::fromStdString(ch.id)));
}

void ChannelOutputWindow::applyOutputBinding(const cir::OutputInfo& out) {
  // Move to screen if requested
  const auto screens = QGuiApplication::screens();
  if (out.screen_index >= 0 && out.screen_index < screens.size()) {
    const QRect g = screens[out.screen_index]->geometry();
    // Move to that screen
    move(g.topLeft());
    resize(g.size());
  }

  if (out.fullscreen) {
    // Make it borderless full-screen
    setWindowFlag(Qt::FramelessWindowHint, true);
    showFullScreen();
  } else {
    setWindowFlag(Qt::FramelessWindowHint, false);
    showNormal();
  }
}

void ChannelOutputWindow::closeEvent(QCloseEvent* ev) {
  emit windowClosed(m_channelIndex);
  QMainWindow::closeEvent(ev);
}

} // namespace runtime_player
