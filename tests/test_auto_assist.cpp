#include <cir/Mesh.hpp>
#include <cir/Types.hpp>

#include <QApplication>
#include <QColor>
#include <QImage>
#include <QPainter>
#include <QThread>

#include <cmath>
#include <cstdlib>
#include <iostream>

#define private public
#include "AutoAssistWidget.hpp"
#undef private

static void require(bool cond, const char* msg) {
  if (!cond) {
    std::cerr << "TEST FAILED: " << msg << "\n";
    std::exit(2);
  }
}

static cir::Project makeProjectWithOneChannel() {
  cir::Project p;
  cir::Channel ch;
  ch.id = "P0";
  ch.mesh.grid_w = 12;
  ch.mesh.grid_h = 8;
  p.channels.push_back(ch);
  return p;
}

static QImage makeCheckerboardFrame(int innerCols, int innerRows) {
  const int squaresCols = innerCols + 1;
  const int squaresRows = innerRows + 1;
  const int cell = 40;
  const int margin = 24;
  const int w = squaresCols * cell + (2 * margin);
  const int h = squaresRows * cell + (2 * margin);

  QImage img(w, h, QImage::Format_RGBA8888);
  img.fill(QColor(235, 235, 235, 255));

  QPainter p(&img);
  p.setPen(Qt::NoPen);
  const QColor dark(25, 25, 25, 255);
  const QColor light(245, 245, 245, 255);

  for (int r = 0; r < squaresRows; ++r) {
    for (int c = 0; c < squaresCols; ++c) {
      const QRect rect(margin + c * cell, margin + r * cell, cell, cell);
      p.fillRect(rect, ((r + c) % 2 == 0) ? dark : light);
    }
  }
  p.end();
  return img;
}

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", QByteArray("offscreen"));
  QApplication app(argc, argv);

  calib_ui::AutoAssistWidget w;
  const cir::Project project = makeProjectWithOneChannel();
  w.setProject(project);

  require(!w.m_btnCapture->isEnabled(), "capture button should be disabled before any frame");
  require(!w.m_btnDetect->isEnabled(), "detect button should be disabled before capture");

  // Optional integration smoke test for capture pipeline.
  // Uses a deterministic GStreamer test source, not real camera hardware.
  w.m_srcCombo->setCurrentIndex(3); // Custom pipeline
  w.m_uri->setText("videotestsrc is-live=true pattern=ball ! videoconvert ! "
                   "video/x-raw,format=RGBx,width=640,height=480,framerate=30/1 ! "
                   "appsink name=sink max-buffers=1 drop=true sync=false");
  w.onStart();
  if (w.m_source.IsRunning()) {
    for (int i = 0; i < 20 && w.m_lastFrame.isNull(); ++i) {
      QCoreApplication::processEvents();
      w.onTick();
      QThread::msleep(20);
    }
    require(!w.m_lastFrame.isNull(), "expected frame from custom videotestsrc pipeline");
    w.onStop();
    require(!w.m_source.IsRunning(), "source should stop");
  }

  // No checkerboard -> should fail and must not emit.
  int emitted = 0;
  int emittedChannel = -1;
  cir::Mesh emittedMesh;
  QObject::connect(&w, &calib_ui::AutoAssistWidget::meshSuggested,
                   [&](int channelIndex, const cir::Mesh& mesh) {
                     ++emitted;
                     emittedChannel = channelIndex;
                     emittedMesh = mesh;
                   });

  w.m_lastFrame = QImage(640, 480, QImage::Format_RGBA8888);
  w.m_lastFrame.fill(QColor(127, 127, 127, 255));
  w.refreshUiState();
  require(w.m_btnCapture->isEnabled(), "capture button should enable after frame exists");

  w.onCapture();
  require(w.m_btnDetect->isEnabled(), "detect button should enable after capture");

  w.m_captured = w.m_lastFrame;
  w.onDetectAndSuggest();
  require(emitted == 0, "meshSuggested must not emit when checkerboard detection fails");

  // Valid checkerboard -> should succeed and emit once.
  w.m_captured = makeCheckerboardFrame(11, 6);
  w.refreshUiState();
  w.onDetectAndSuggest();

  require(emitted == 1, "meshSuggested must emit once on successful detection");
  require(emittedChannel == 0, "meshSuggested channel index mismatch");
  require(emittedMesh.Valid(), "suggested mesh should be valid");
  require(emittedMesh.grid_w == project.channels[0].mesh.grid_w, "suggested mesh grid_w mismatch");
  require(emittedMesh.grid_h == project.channels[0].mesh.grid_h, "suggested mesh grid_h mismatch");

  bool nonIdentityUvFound = false;
  for (int y = 0; y < emittedMesh.grid_h; ++y) {
    for (int x = 0; x < emittedMesh.grid_w; ++x) {
      const auto& v = emittedMesh.vertices[(size_t)y * (size_t)emittedMesh.grid_w + (size_t)x];
      const float u0 = (emittedMesh.grid_w <= 1) ? 0.0f : (float)x / (float)(emittedMesh.grid_w - 1);
      const float v0 = (emittedMesh.grid_h <= 1) ? 0.0f : (float)y / (float)(emittedMesh.grid_h - 1);
      if (std::fabs(v.u - u0) > 0.02f || std::fabs(v.v - v0) > 0.02f) {
        nonIdentityUvFound = true;
        break;
      }
    }
    if (nonIdentityUvFound) break;
  }
  require(nonIdentityUvFound, "expected non-identity UV warp for checkerboard-guided mesh");

  // Metadata refresh should drop stale capture and disable detect until recapture.
  w.updateProjectMetadata(project);
  require(!w.m_btnDetect->isEnabled(), "detect button should disable after metadata refresh");

  std::cout << "cir_tests.auto_assist OK\n";
  return 0;
}
