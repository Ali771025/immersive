#include "MainWindow.hpp"
#include "WarpView.hpp"
#include "MultiPreviewWidget.hpp"
#include "MeshEditor2DWidget.hpp"
#include "MeshEditor3DWidget.hpp"
#include "../../common/WorkspaceStyle.hpp"

#include <QMenuBar>
#include <QKeySequence>
#include <QFileDialog>
#include <QMessageBox>
#include <QStatusBar>
#include <QDockWidget>
#include <QTabWidget>
#include <QFormLayout>
#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGroupBox>
#include <QSplitter>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QLabel>
#include <QComboBox>
#include <QLineEdit>
#include <QPushButton>
#include <QSpinBox>
#include <QTableWidget>
#include <QHeaderView>
#include <QAbstractItemView>
#include <QGuiApplication>
#include <QScreen>
#include <QTableWidgetItem>
#include <QSignalBlocker>
#include <QStyle>
#include <QCoreApplication>

#include <algorithm>
#include <chrono>
#include <QFileSystemWatcher>
#include <QTimer>
#include <QToolBar>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <unordered_set>

#include <cir/ProjectIO.hpp>
#include <cir/MeshIO.hpp>
#include <cir/MeshGenerator.hpp>

namespace runtime_player {

static std::filesystem::path toFs(const QString& s) {
  return std::filesystem::path(s.toStdString());
}

static std::optional<std::filesystem::path> resolveProjectDir(const std::filesystem::path& input) {
  if (input.empty()) return std::nullopt;

  std::error_code ec;
  std::filesystem::path p = input;

  // If user points directly to project.cir.json, use its parent directory.
  if (std::filesystem::is_regular_file(p, ec) &&
      p.filename() == cir::ProjectIO::kProjectJsonName) {
    p = p.parent_path();
  }

  // Walk up to find the nearest ancestor that contains project.cir.json.
  std::filesystem::path cur = p;
  while (!cur.empty()) {
    const auto jsonPath = cur / cir::ProjectIO::kProjectJsonName;
    if (std::filesystem::exists(jsonPath, ec)) {
      const auto canon = std::filesystem::weakly_canonical(cur, ec);
      if (!ec) return canon;
      return cur;
    }
    const auto parent = cur.parent_path();
    if (parent == cur) break;
    cur = parent;
  }
  return std::nullopt;
}

static std::optional<std::filesystem::path> findSampleProjectDir(const std::filesystem::path& name) {
  const auto relative = std::filesystem::path("assets/sample_projects") / name;
  std::vector<std::filesystem::path> candidates;
  candidates.push_back(std::filesystem::current_path() / relative);

  const QString appDir = QCoreApplication::applicationDirPath();
  if (!appDir.isEmpty()) {
    const auto base = toFs(appDir);
    candidates.push_back(base / "../../.." / relative);
    candidates.push_back(base / "../.." / relative);
    candidates.push_back(base / ".." / relative);
  }

  std::error_code ec;
  for (auto p : candidates) {
    const auto jsonPath = p / cir::ProjectIO::kProjectJsonName;
    if (std::filesystem::exists(jsonPath, ec)) {
      const auto canon = std::filesystem::weakly_canonical(p, ec);
      if (!ec) return canon;
      return p;
    }
  }
  return std::nullopt;
}

static std::string quoteGst(const std::string& s) {
  std::string out = "\"";
  out.reserve(s.size() + 2);
  for (char c : s) {
    if (c == '"') out += "\\\"";
    else out += c;
  }
  out += "\"";
  return out;
}

static bool isAllDigits(const std::string& s) {
  if (s.empty()) return false;
  for (char c : s) {
    if (c < '0' || c > '9') return false;
  }
  return true;
}

static std::string normalizeV4l2Device(const std::string& s) {
  if (s.empty()) return "/dev/video0";
  if (s.rfind("/dev/video", 0) == 0 || s.rfind("/dev/v4l/", 0) == 0) return s;
  if (isAllDigits(s)) return "/dev/video" + s;
  return s;
}

static bool devicePathExists(const std::string& p) {
  if (p.empty()) return false;
  std::error_code ec;
  return std::filesystem::exists(std::filesystem::path(p), ec);
}

static std::vector<std::string> enumerateUsbVideoDevices() {
  std::vector<std::string> out;
  std::error_code ec;

  const std::filesystem::path byIdDir("/dev/v4l/by-id");
  if (std::filesystem::exists(byIdDir, ec) && std::filesystem::is_directory(byIdDir, ec)) {
    for (const auto& ent : std::filesystem::directory_iterator(byIdDir, ec)) {
      if (ec) break;
      const auto p = ent.path().string();
      if (devicePathExists(p)) out.push_back(p);
    }
  }

  const std::filesystem::path devDir("/dev");
  if (std::filesystem::exists(devDir, ec) && std::filesystem::is_directory(devDir, ec)) {
    for (const auto& ent : std::filesystem::directory_iterator(devDir, ec)) {
      if (ec) break;
      const auto name = ent.path().filename().string();
      if (name.rfind("video", 0) == 0) {
        const auto p = ent.path().string();
        if (devicePathExists(p)) out.push_back(p);
      }
    }
  }

  std::sort(out.begin(), out.end());
  out.erase(std::unique(out.begin(), out.end()), out.end());
  return out;
}

static std::string resolveUsbDeviceOrFallback(const std::string& uri) {
  const std::string norm = normalizeV4l2Device(uri);
  if (devicePathExists(norm)) return norm;

  const auto devs = enumerateUsbVideoDevices();
  if (!devs.empty()) return devs.front();

  return norm;
}

static std::vector<std::string> buildStartCandidates(const cir::video::SourceConfig& cfg) {
  std::vector<std::string> out;
  auto addUnique = [&](const std::string& p) {
    if (p.empty()) return;
    if (std::find(out.begin(), out.end(), p) == out.end()) out.push_back(p);
  };

  if (cfg.type == cir::video::SourceType::USB && cfg.width > 0 && cfg.height > 0 && cfg.fps > 0) {
    const auto source = "v4l2src device=" + quoteGst(normalizeV4l2Device(cfg.uri_or_path)) +
                        " do-timestamp=true ! ";
    const auto caps = ",width=" + std::to_string(cfg.width) + ",height=" + std::to_string(cfg.height) +
                      ",framerate=" + std::to_string(cfg.fps) + "/1";
    const std::string tail = std::string(" ! videoconvert ! video/x-raw,format=") +
        (cfg.prefer_hdr ? "RGBA64_LE" : "RGBx") + " ! appsink name=sink max-buffers=1 drop=true sync=false";
    // Negotiate a real camera mode before falling back to scaling and videorate.
    addUnique(source + "video/x-raw" + caps + tail);
    addUnique(source + "image/jpeg" + caps + " ! jpegdec" + tail);
  }
  addUnique(cir::video::BuildPipeline(cfg));

  auto fallback = cfg;
  if (fallback.prefer_hdr) {
    fallback.prefer_hdr = false;
    addUnique(cir::video::BuildPipeline(fallback));
  }
  if ((fallback.type == cir::video::SourceType::RTSP || fallback.type == cir::video::SourceType::File) &&
      fallback.prefer_nvidia) {
    fallback.prefer_nvidia = false;
    addUnique(cir::video::BuildPipeline(fallback));
  }

  if (cfg.type == cir::video::SourceType::USB) {
    const std::string dev = normalizeV4l2Device(cfg.uri_or_path);
    const std::string appsink = "appsink name=sink max-buffers=1 drop=true sync=false";
    const std::string devQ = quoteGst(dev);

    // Most tolerant path: let videoconvert choose sink format.
    addUnique("v4l2src device=" + devQ +
              " do-timestamp=true ! videoconvert ! " + appsink);

    // Relaxed fallback (device default caps)
    addUnique("v4l2src device=" + devQ +
              " do-timestamp=true ! videoconvert ! video/x-raw,format=RGBx ! " + appsink);
    addUnique("v4l2src device=" + devQ +
              " do-timestamp=true ! videoconvert ! video/x-raw,format=xRGB ! " + appsink);
    addUnique("v4l2src device=" + devQ +
              " do-timestamp=true ! videoconvert ! video/x-raw,format=BGRA ! " + appsink);

    // Many HDMI capture dongles output MJPEG by default.
    addUnique("v4l2src device=" + devQ +
              " do-timestamp=true ! image/jpeg ! jpegdec ! videoconvert ! " + appsink);
    addUnique("v4l2src device=" + devQ +
              " do-timestamp=true ! image/jpeg ! jpegdec ! videoconvert ! video/x-raw,format=xRGB ! " + appsink);

    // Fallback with requested size only (drop strict fps cap).
    if (cfg.width > 0 && cfg.height > 0) {
      addUnique("v4l2src device=" + devQ +
                " do-timestamp=true ! video/x-raw,width=" + std::to_string(cfg.width) +
                ",height=" + std::to_string(cfg.height) +
                " ! videoconvert ! " + appsink);
      addUnique("v4l2src device=" + devQ +
                " do-timestamp=true ! video/x-raw,width=" + std::to_string(cfg.width) +
                ",height=" + std::to_string(cfg.height) +
                " ! videoconvert ! video/x-raw,format=RGBx ! " + appsink);
    }
  }

  return out;
}

static bool waitForFirstFrame(const std::shared_ptr<cir::video::GstVideoSource>& src, int timeoutMs,
                              std::string& error) {
  if (!src) return false;
  const int stepMs = 40;
  int waited = 0;
  while (waited < timeoutMs) {
    if (src->FramesReceived() > 0) return true;
    if (src->PopLastError(&error)) return false;
    std::this_thread::sleep_for(std::chrono::milliseconds(stepMs));
    waited += stepMs;
  }
  return src->FramesReceived() > 0;
}

static int countUniqueRunningSources(const std::vector<std::shared_ptr<cir::video::GstVideoSource>>& videos) {
  std::vector<const cir::video::GstVideoSource*> uniq;
  uniq.reserve(videos.size());
  for (const auto& v : videos) {
    if (!v || !v->IsRunning()) continue;
    const auto* p = v.get();
    if (std::find(uniq.begin(), uniq.end(), p) == uniq.end()) {
      uniq.push_back(p);
    }
  }
  return (int)uniq.size();
}

static QDoubleSpinBox* makeDouble(double min, double max, double step, int decimals) {
  auto* s = new QDoubleSpinBox();
  s->setRange(min, max);
  s->setSingleStep(step);
  s->setDecimals(decimals);
  return s;
}

static QSpinBox* makeInt(int min, int max, int step) {
  auto* s = new QSpinBox();
  s->setRange(min, max);
  s->setSingleStep(step);
  return s;
}

static WarpView::BlendMode toBlendMode(const std::string& m) {
  if (m == "multiband") return WarpView::BlendMode::MultiBand;
  if (m == "poisson") return WarpView::BlendMode::Poisson;
  return WarpView::BlendMode::Simple;
}

int MainWindow::tabIndexToChannel(int tabIdx) const {
  int offset = 0;
  if (m_multiTab) offset += 1;
  if (m_meshEditTab) offset += 1;
  if (m_outputsTab) offset += 1;
  return tabIdx - offset;
}

int MainWindow::channelToTabIndex(int channelIdx) const {
  int offset = 0;
  if (m_multiTab) offset += 1;
  if (m_meshEditTab) offset += 1;
  if (m_outputsTab) offset += 1;
  return channelIdx + offset;
}

void MainWindow::refreshMultiPreview() {
  if (!m_multiPreview) return;
  if (!m_projectDir.has_value()) return;
  m_multiPreview->setProjectData(*m_projectDir, m_project.channels, m_runtimeEnabled,
                                 m_project.preview_horizontal_overlap);
  m_multiPreview->setGlobalBrightness(m_globalBrightnessValue);
  const bool testPattern = (m_sourceType && m_sourceType->currentData().toInt() == (int)cir::video::SourceType::TestPattern);
  auto videos = channelVideos();
  const int uniqueLive = countUniqueRunningSources(videos);
  m_multiPreview->setVideoSources(videos);
  m_multiPreview->setTestPatternEnabled(testPattern || uniqueLive == 0);
  const int mode = m_overlayMode ? m_overlayMode->currentData().toInt() : 0;
  m_multiPreview->setOverlayMode(static_cast<MultiPreviewWidget::OverlayMode>(mode));
}

void MainWindow::refreshMeshEditorChannels() {
  if (!m_meshEditChannel || !m_meshEdit2D || !m_meshEdit3D) return;

  const int prevIdx = m_meshEditChannel->currentIndex();
  QSignalBlocker blocker(m_meshEditChannel);
  m_meshEditChannel->clear();
  for (const auto& ch : m_project.channels) {
    m_meshEditChannel->addItem(QString::fromStdString(ch.id));
  }

  const bool hasChannels = !m_project.channels.empty();
  if (m_meshEditSave) m_meshEditSave->setEnabled(hasChannels);
  if (m_meshEditReload) m_meshEditReload->setEnabled(hasChannels);
  m_meshEditChannel->setEnabled(hasChannels);

  if (m_meshEdit3D) {
    m_meshEdit3D->setSurface(m_project.surface);
  }

  if (!hasChannels) {
    m_meshEdit2D->setMesh({});
    m_meshEdit3D->setMesh({});
    return;
  }

  const int idx = std::clamp(prevIdx, 0, (int)m_project.channels.size() - 1);
  m_meshEditChannel->setCurrentIndex(idx);
  setMeshEditorChannel(idx);
}

void MainWindow::setMeshEditorChannel(int channelIdx) {
  if (!m_meshEdit2D || !m_meshEdit3D) return;
  if (channelIdx < 0 || channelIdx >= (int)m_channelMeshes.size()) {
    m_meshEdit2D->setMesh({});
    m_meshEdit3D->setMesh({});
    return;
  }
  m_meshEdit2D->setMesh(m_channelMeshes[(size_t)channelIdx]);
  m_meshEdit3D->setMesh(m_channelMeshes[(size_t)channelIdx]);
}

MainWindow::MainWindow(const std::optional<std::filesystem::path>& openAtStart,
                       bool watchFiles)
  : m_watchFiles(watchFiles) {
  setObjectName("RuntimePlayerWindow");
  setAutoFillBackground(true);

  m_tabs = new QTabWidget(this);
  m_tabs->setObjectName("RuntimeTabs");
  setCentralWidget(m_tabs);

  initLogForProject();

  // Multi-projector preview tab (composite)
  auto* multiContainer = new QWidget(this);
  multiContainer->setObjectName("MultiPreviewContainer");
  auto* multiLayout = new QVBoxLayout(multiContainer);
  multiLayout->setContentsMargins(12, 12, 12, 12);
  multiLayout->setSpacing(10);

  auto* overlayBar = new QWidget(multiContainer);
  overlayBar->setObjectName("PreviewToolbar");
  auto* overlayRow = new QHBoxLayout(overlayBar);
  overlayRow->setContentsMargins(12, 8, 12, 8);
  overlayRow->setSpacing(10);
  m_previewLayout = new QComboBox(overlayBar);
  m_previewLayout->setObjectName("PreviewLayout");
  m_previewLayout->setAccessibleName("Preview layout");
  m_previewLayout->addItem("Blend Preview", false);
  m_previewLayout->addItem("Separate Outputs", true);
  overlayRow->addWidget(m_previewLayout);
  auto* overlayLabel = new QLabel("&Overlay", overlayBar);
  overlayRow->addWidget(overlayLabel);
  m_overlayMode = new QComboBox(overlayBar);
  m_overlayMode->setMinimumWidth(160);
  m_overlayMode->addItem("Off", 0);
  m_overlayMode->addItem("Blend mask", 1);
  m_overlayMode->addItem("Black mask", 2);
  m_overlayMode->addItem("Gain map", 3);
  m_overlayMode->addItem("Color matrix", 4);
  overlayLabel->setBuddy(m_overlayMode);
  overlayRow->addWidget(m_overlayMode);
  overlayRow->addStretch(1);
  multiLayout->addWidget(overlayBar);

  m_multiPreview = new MultiPreviewWidget(multiContainer);
  multiLayout->addWidget(m_multiPreview, 1);
  m_multiTab = multiContainer;
  m_tabs->addTab(m_multiTab, "Multi Preview");

  createMeshEditorTab();
  if (m_meshEditTab) {
    m_tabs->addTab(m_meshEditTab, "Mesh Editor 3D");
  }
  createOutputsTab();

  createMenus();
  auto* inputDock = createVideoDock();
  auto* controlsDock = createControlsDock();
  setTabPosition(Qt::RightDockWidgetArea, QTabWidget::North);
  tabifyDockWidget(inputDock, controlsDock);
  resizeDocks({inputDock}, {320}, Qt::Horizontal);
  inputDock->raise();
  auto* viewMenu = menuBar()->addMenu("&View");
  viewMenu->addAction(inputDock->toggleViewAction());
  viewMenu->addAction(controlsDock->toggleViewAction());
  viewMenu->addAction("Outputs", this, [this] { m_tabs->setCurrentWidget(m_outputsTab); });
  connect(m_previewLayout, qOverload<int>(&QComboBox::currentIndexChanged), this, [this](int) {
    m_multiPreview->setSeparateOutputs(m_previewLayout->currentData().toBool());
  });

  connect(m_overlayMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int) {
    if (!m_multiPreview) return;
    const int mode = m_overlayMode ? m_overlayMode->currentData().toInt() : 0;
    m_multiPreview->setOverlayMode(static_cast<MultiPreviewWidget::OverlayMode>(mode));
  });

  connect(m_tabs, &QTabWidget::currentChanged, this, &MainWindow::onTabChanged);

  if (m_watchFiles) {
    setupWatcher();
  }

  refreshMeshEditorChannels();

  // FPS timer
  m_fpsTimer = new QTimer(this);
  connect(m_fpsTimer, &QTimer::timeout, this, &MainWindow::onUpdateFpsTick);
  m_fpsTimer->start(500);

  statusBar()->showMessage("Open a .cir project to begin.");
  setWindowTitle("calibration_ir - runtime_player ");

  if (openAtStart.has_value()) {
    try {
      loadProjectDir(*openAtStart);
    } catch (const std::exception& e) {
      QMessageBox::critical(this, "Open failed", e.what());
    }
  }
}

void MainWindow::createMenus() {
  auto* fileMenu = menuBar()->addMenu("&File");
  QAction* aOpen = fileMenu->addAction("&Open Project...");
  QAction* aReload = fileMenu->addAction("&Reload Project");
  fileMenu->addSeparator();
  QAction* aExit = fileMenu->addAction("E&xit");

  connect(aOpen, &QAction::triggered, this, &MainWindow::onOpenProject);
  connect(aReload, &QAction::triggered, this, &MainWindow::onReloadProject);
  connect(aExit, &QAction::triggered, this, &QWidget::close);
  aOpen->setShortcut(QKeySequence::Open);
  aReload->setShortcut(QKeySequence::Refresh);

  auto* toolbar = addToolBar("Project");
  toolbar->setMovable(false);
  toolbar->addAction(aOpen);
  toolbar->addAction(aReload);
  toolbar->addSeparator();
  m_projectLabel = new QLabel("No project open", toolbar);
  m_projectLabel->setMaximumWidth(360);
  toolbar->addWidget(m_projectLabel);
}

QDockWidget* MainWindow::createControlsDock() {
  auto* dock = new QDockWidget("Warp / Blend", this);
  dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

  auto* panel = new QWidget(dock);
  panel->setObjectName("ControlsDockPanel");
  auto* vbox = new QVBoxLayout(panel);
  vbox->setContentsMargins(12, 12, 12, 12);
  vbox->setSpacing(10);

  auto* projectGroup = new QGroupBox("Output", panel);
  auto* projectLayout = new QFormLayout(projectGroup);
  projectLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  m_globalBrightness = makeDouble(0.0, 2.0, 0.01, 2);
  m_globalBrightness->setValue(1.0);
  projectLayout->addRow("Global Brightness", m_globalBrightness);

  auto* blendGroup = new QGroupBox("Blend Tuning", panel);
  auto* blendLayout = new QFormLayout(blendGroup);
  blendLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  m_blendGamma = makeDouble(0.1, 5.0, 0.05, 2);
  m_blendGamma->setValue(1.0);
  blendLayout->addRow("Blend Gamma", m_blendGamma);

  m_blendMode = new QComboBox(panel);
  m_blendMode->addItem("Simple ramp", 0);
  m_blendMode->addItem("Multi-band (low/high split)", 1);
  m_blendMode->addItem("Gradient-domain (Poisson-lite)", 2);
  blendLayout->addRow("Blend Mode", m_blendMode);

  m_mbLowLod = makeDouble(0.0, 4.0, 0.1, 2);
  m_mbLowLod->setValue(1.5);
  m_mbLowLod->setToolTip("Active for Multi-band blend mode.");
  blendLayout->addRow("MB Low LOD", m_mbLowLod);

  m_mbHighSharpness = makeDouble(0.1, 8.0, 0.1, 2);
  m_mbHighSharpness->setValue(2.0);
  m_mbHighSharpness->setToolTip("Active for Multi-band blend mode.");
  blendLayout->addRow("MB High Sharpness", m_mbHighSharpness);

  m_poissonMix = makeDouble(0.0, 1.0, 0.01, 2);
  m_poissonMix->setValue(0.0);
  m_poissonMix->setToolTip("Active for Gradient-domain (Poisson) blend mode.");
  blendLayout->addRow("Poisson Mix", m_poissonMix);

  auto* channelGroup = new QGroupBox("Channel", panel);
  auto* channelLayout = new QFormLayout(channelGroup);
  channelLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  m_blackLift = makeDouble(0.0, 0.30, 0.005, 3);
  m_blackLift->setValue(0.0);
  channelLayout->addRow("Black Lift (add)", m_blackLift);

  m_channelEnabled = new QCheckBox(panel);
  m_channelEnabled->setChecked(true);
  channelLayout->addRow("Channel Enabled", m_channelEnabled);

  vbox->addWidget(projectGroup);
  vbox->addWidget(blendGroup);
  vbox->addWidget(channelGroup);
  vbox->addStretch(1);
  panel->setLayout(vbox);
  dock->setWidget(cir::ui::scrollWorkspacePanel(panel));
  addDockWidget(Qt::RightDockWidgetArea, dock);

  connect(m_globalBrightness, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onGlobalBrightnessChanged);
  connect(m_blendGamma, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onBlendGammaChanged);
  connect(m_blendMode, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onBlendModeChanged);
  connect(m_mbLowLod, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onMbLowLodChanged);
  connect(m_mbHighSharpness, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onMbHighSharpnessChanged);
  connect(m_poissonMix, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onPoissonMixChanged);
  connect(m_blackLift, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MainWindow::onBlackLiftChanged);
  connect(m_channelEnabled, &QCheckBox::stateChanged, this, &MainWindow::onChannelEnabledChanged);

  updateBlendModeUi();
  return dock;
}

QDockWidget* MainWindow::createVideoDock() {
  auto* dock = new QDockWidget("Video Input", this);
  dock->setAllowedAreas(Qt::LeftDockWidgetArea | Qt::RightDockWidgetArea);

  auto* panel = new QWidget(dock);
  panel->setObjectName("VideoDockPanel");
  auto* vbox = new QVBoxLayout(panel);
  vbox->setContentsMargins(12, 12, 12, 12);
  vbox->setSpacing(10);

  auto* sourceGroup = new QGroupBox("Source", panel);
  auto* sourceLayout = new QFormLayout(sourceGroup);
  sourceLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  m_sourceType = new QComboBox(panel);
  m_sourceType->addItem("Test Pattern", (int)cir::video::SourceType::TestPattern);
  m_sourceType->addItem("RTSP Stream", (int)cir::video::SourceType::RTSP);
  m_sourceType->addItem("CSI Camera", (int)cir::video::SourceType::CSI);
  m_sourceType->addItem("USB Capture", (int)cir::video::SourceType::USB);
  m_sourceType->addItem("Video File", (int)cir::video::SourceType::File);
  m_sourceType->addItem("Custom Pipeline", (int)cir::video::SourceType::Custom);
  sourceLayout->addRow("Source Type", m_sourceType);

  m_sourceUri = new QLineEdit(panel);
  m_sourceUri->setPlaceholderText("Global fallback URI (per-channel URI is in Outputs table)");
  m_sourceUri->setClearButtonEnabled(true);
  sourceLayout->addRow("URI / Path", m_sourceUri);

  m_customPipeline = new QLineEdit(panel);
  m_customPipeline->setPlaceholderText("GStreamer pipeline ending in: appsink name=sink ...");
  m_customPipeline->setClearButtonEnabled(true);
  sourceLayout->addRow("Custom Pipeline", m_customPipeline);

  auto* captureGroup = new QGroupBox("Capture", panel);
  auto* captureLayout = new QFormLayout(captureGroup);
  captureLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  m_camW = makeInt(160, 8192, 16); m_camW->setValue(1280);
  m_camH = makeInt(120, 8192, 16); m_camH->setValue(720);
  m_camFps = makeInt(1, 240, 1); m_camFps->setValue(30);
  captureLayout->addRow("Cam Width", m_camW);
  captureLayout->addRow("Cam Height", m_camH);
  captureLayout->addRow("Cam FPS", m_camFps);

  m_rtspLatency = makeInt(0, 2000, 10); m_rtspLatency->setValue(50);
  captureLayout->addRow("RTSP latency (ms)", m_rtspLatency);

  auto* optionsGroup = new QGroupBox("Options", panel);
  auto* optionsLayout = new QFormLayout(optionsGroup);
  optionsLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);

  m_preferNvidia = new QCheckBox(panel);
  m_preferNvidia->setChecked(true);
  optionsLayout->addRow("Prefer NVIDIA elements", m_preferNvidia);

  m_preferHdr = new QCheckBox(panel);
  m_preferHdr->setChecked(false);
  optionsLayout->addRow("Prefer HDR / RGBA64", m_preferHdr);

  auto* controlGroup = new QGroupBox("Control", panel);
  auto* controlLayout = new QHBoxLayout(controlGroup);
  controlLayout->setContentsMargins(8, 6, 8, 6);
  m_btnStart = new QPushButton("Start", panel);
  m_btnStart->setObjectName("StartButton");
  m_btnStart->setProperty("primary", true);
  m_btnStop = new QPushButton("Stop", panel);
  m_btnStop->setObjectName("StopButton");
  m_btnStop->setEnabled(false);
  controlLayout->addWidget(m_btnStart);
  controlLayout->addWidget(m_btnStop);
  controlLayout->addStretch(1);

  auto* statusGroup = new QGroupBox("Status", panel);
  auto* statusLayout = new QFormLayout(statusGroup);
  statusLayout->setLabelAlignment(Qt::AlignLeft | Qt::AlignVCenter);
  m_videoStatus = new QLabel("stopped", panel);
  m_videoStatus->setObjectName("VideoStatus");
  m_fpsLabel = new QLabel("FPS: -", panel);
  m_fpsLabel->setObjectName("FpsLabel");
  m_videoStatus->setWordWrap(true);
  m_fpsLabel->setWordWrap(true);
  statusLayout->addRow(m_videoStatus);
  statusLayout->addRow(m_fpsLabel);

  vbox->addWidget(sourceGroup);
  vbox->addWidget(controlGroup);
  vbox->addWidget(statusGroup);
  vbox->addWidget(captureGroup);
  vbox->addWidget(optionsGroup);
  vbox->addStretch(1);

  panel->setLayout(vbox);
  dock->setWidget(cir::ui::scrollWorkspacePanel(panel));
  addDockWidget(Qt::RightDockWidgetArea, dock);

  connect(m_btnStart, &QPushButton::clicked, this, &MainWindow::onVideoStart);
  connect(m_btnStop, &QPushButton::clicked, this, &MainWindow::onVideoStop);
  connect(m_sourceType, qOverload<int>(&QComboBox::currentIndexChanged), this, &MainWindow::onVideoTypeChanged);

  setVideoStatus("stopped");
  onVideoTypeChanged(0);
  return dock;
}

void MainWindow::createOutputsTab() {
  auto* panel = new QWidget(m_tabs);
  auto* v = new QVBoxLayout(panel);

  auto* openRow = new QHBoxLayout();
  m_btnOpenProjectFromOutputs = new QPushButton("Open Project...", panel);
  m_btnLoadThreeUsbSample = new QPushButton("Load 3-USB Sample", panel);
  auto* singleUsbDemo = new QPushButton("Start Single USB Demo", panel);
  openRow->addWidget(m_btnOpenProjectFromOutputs);
  openRow->addWidget(m_btnLoadThreeUsbSample);
  openRow->addWidget(singleUsbDemo);
  openRow->addStretch(1);
  v->addLayout(openRow);

  m_outputsTable = new QTableWidget(panel);
  m_outputsTable->setObjectName("OutputsTable");
  m_outputsTable->setColumnCount(5);
  m_outputsTable->setHorizontalHeaderLabels(QStringList() << "Channel" << "Enabled" << "Screen Index" << "Fullscreen" << "Video URI");
  m_outputsTable->horizontalHeader()->setSectionResizeMode(0, QHeaderView::ResizeToContents);
  m_outputsTable->horizontalHeader()->setSectionResizeMode(1, QHeaderView::ResizeToContents);
  m_outputsTable->horizontalHeader()->setSectionResizeMode(2, QHeaderView::ResizeToContents);
  m_outputsTable->horizontalHeader()->setSectionResizeMode(3, QHeaderView::ResizeToContents);
  m_outputsTable->horizontalHeader()->setSectionResizeMode(4, QHeaderView::Stretch);
  m_outputsTable->setSelectionMode(QAbstractItemView::NoSelection);
  m_outputsTable->setEditTriggers(QAbstractItemView::NoEditTriggers);
  m_outputsTable->setAlternatingRowColors(true);
  m_outputsTable->setShowGrid(false);
  m_outputsTable->verticalHeader()->setVisible(false);
  m_outputsTable->verticalHeader()->setDefaultSectionSize(34);

  v->addWidget(m_outputsTable);

  auto* btnRow = new QHBoxLayout();
  m_btnOpenOutputs = new QPushButton("Open Outputs", panel);
  m_btnCloseOutputs = new QPushButton("Close Outputs", panel);
  m_btnSaveOutputLayout = new QPushButton("Save Output Layout", panel);
  m_btnSaveOutputLayout->setProperty("primary", true);
  btnRow->addWidget(m_btnOpenOutputs);
  btnRow->addWidget(m_btnCloseOutputs);
  btnRow->addStretch(1);
  btnRow->addWidget(m_btnSaveOutputLayout);
  v->addLayout(btnRow);

  m_outputsTab = panel;
  m_tabs->addTab(panel, "Outputs");

  connect(m_btnOpenProjectFromOutputs, &QPushButton::clicked, this, &MainWindow::onOpenProject);
  connect(m_btnLoadThreeUsbSample, &QPushButton::clicked, this, [this]() {
    loadSampleProject("three_usb_warp_blend.cir");
  });
  connect(singleUsbDemo, &QPushButton::clicked, this, &MainWindow::openSingleUsbDemo);

  connect(m_btnOpenOutputs, &QPushButton::clicked, this, &MainWindow::onOpenOutputs);
  connect(m_btnCloseOutputs, &QPushButton::clicked, this, &MainWindow::onCloseOutputs);
  connect(m_btnSaveOutputLayout, &QPushButton::clicked, this, &MainWindow::onSaveOutputLayoutToProject);

  // We'll connect table changes after rows are created (rebuildOutputsUi).
}

bool MainWindow::loadSampleProject(const std::filesystem::path& name) {
  const auto sample = findSampleProjectDir(name);
  if (!sample) {
    QMessageBox::warning(this, "Sample project not found",
                         "Could not find " + QString::fromStdString(name.string()));
    return false;
  }
  try {
    loadProjectDir(*sample);
    return true;
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Open sample failed", e.what());
    return false;
  }
}

void MainWindow::openSingleUsbDemo() {
  if (!loadSampleProject("single_usb_three_virtual_outputs.cir")) return;
  m_tabs->setCurrentWidget(m_multiTab);
  m_previewLayout->setCurrentIndex(m_previewLayout->findData(false));
  if (anyVideoRunning()) onVideoStop();
  m_runtimeEnabled.assign(m_project.channels.size(), true);
  rebuildOutputsUi();
  m_sourceType->setCurrentIndex(m_sourceType->findData(static_cast<int>(cir::video::SourceType::USB)));
  m_camW->setValue(1280);
  m_camH->setValue(720);
  m_camFps->setValue(30);
  onVideoStart();
}

void MainWindow::createMeshEditorTab() {
  auto* container = new QWidget(this);
  container->setObjectName("MeshEditorTab");
  auto* vbox = new QVBoxLayout(container);
  vbox->setContentsMargins(12, 12, 12, 12);
  vbox->setSpacing(8);

  auto* bar = new QWidget(container);
  auto* barLayout = new QHBoxLayout(bar);
  barLayout->setContentsMargins(0, 0, 0, 0);
  barLayout->setSpacing(8);
  barLayout->addWidget(new QLabel("Channel:", bar));
  m_meshEditChannel = new QComboBox(bar);
  m_meshEditChannel->setMinimumWidth(160);
  barLayout->addWidget(m_meshEditChannel);
  barLayout->addStretch(1);
  m_meshEditReload = new QPushButton("Reload Mesh", bar);
  m_meshEditSave = new QPushButton("Save Mesh", bar);
  barLayout->addWidget(m_meshEditReload);
  barLayout->addWidget(m_meshEditSave);
  vbox->addWidget(bar);

  auto* split = new QSplitter(Qt::Horizontal, container);
  m_meshEdit2D = new MeshEditor2DWidget(split);
  m_meshEdit3D = new MeshEditor3DWidget(split);
  split->addWidget(m_meshEdit2D);
  split->addWidget(m_meshEdit3D);
  split->setStretchFactor(0, 1);
  split->setStretchFactor(1, 1);
  vbox->addWidget(split, 1);

  m_meshEditInfo = new QLabel(
    "2D: left-drag a point. 3D: left-drag to move on surface, right-drag to orbit, middle-drag to pan, wheel to zoom.",
    container);
  m_meshEditInfo->setWordWrap(true);
  vbox->addWidget(m_meshEditInfo);

  container->setLayout(vbox);
  m_meshEditTab = container;

  connect(m_meshEditChannel, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &MainWindow::onMeshEditorChannelChanged);
  connect(m_meshEditReload, &QPushButton::clicked, this, &MainWindow::onMeshEditorReload);
  connect(m_meshEditSave, &QPushButton::clicked, this, &MainWindow::onMeshEditorSave);
  connect(m_meshEdit2D, &MeshEditor2DWidget::meshEdited, this, &MainWindow::onMeshEditorMeshEdited);
  connect(m_meshEdit3D, &MeshEditor3DWidget::meshEdited, this, &MainWindow::onMeshEditorMeshEdited);
}


void MainWindow::onVideoTypeChanged(int) {
  // Light UI guidance
  auto t = (cir::video::SourceType)m_sourceType->currentData().toInt();
  m_customPipeline->setEnabled(t == cir::video::SourceType::Custom);
  m_sourceUri->setEnabled(t != cir::video::SourceType::TestPattern);
}

void MainWindow::setVideoStatus(const QString& s) {
  if (!m_videoStatus) return;
  m_videoStatus->setText(s);
  QString key = s.toLower();
  key.replace(' ', '_');
  m_videoStatus->setProperty("status", key);
  m_videoStatus->style()->unpolish(m_videoStatus);
  m_videoStatus->style()->polish(m_videoStatus);
  m_videoStatus->update();
}

void MainWindow::initLogForProject() {
  if (!m_log) m_log = std::make_unique<cir::RotatingLog>();
  const std::filesystem::path baseDir = m_projectDir.has_value()
    ? *m_projectDir
    : std::filesystem::current_path();
  const auto logPath = baseDir / "logs" / "runtime_player.log";
  m_log->Open(logPath, 5 * 1024 * 1024, 3);
  logLine(cir::LogLevel::Info, "log started: " + logPath.string());
}

void MainWindow::logLine(cir::LogLevel level, const std::string& msg) {
  if (m_log) m_log->Write(level, msg);
}

cir::video::SourceConfig MainWindow::currentSourceConfig() const {
  cir::video::SourceConfig cfg;
  cfg.type = (cir::video::SourceType)m_sourceType->currentData().toInt();
  cfg.uri_or_path = m_sourceUri->text().toStdString();
  cfg.custom_pipeline = m_customPipeline->text().toStdString();
  cfg.width = m_camW->value();
  cfg.height = m_camH->value();
  cfg.fps = m_camFps->value();
  cfg.rtsp_latency_ms = m_rtspLatency->value();
  cfg.prefer_nvidia = m_preferNvidia->isChecked();
  cfg.prefer_hdr = m_preferHdr->isChecked();
  return cfg;
}

cir::video::SourceConfig MainWindow::sourceConfigForChannel(int channelIdx) const {
  auto cfg = currentSourceConfig();
  if (channelIdx >= 0 && channelIdx < (int)m_project.channels.size()) {
    const auto& ch = m_project.channels[(size_t)channelIdx];
    if (!ch.video_input.uri_or_path.empty()) {
      cfg.uri_or_path = ch.video_input.uri_or_path;
      if (cfg.type == cir::video::SourceType::File && m_projectDir &&
          cfg.uri_or_path.find("://") == std::string::npos) {
        cfg.uri_or_path = (*m_projectDir / cfg.uri_or_path).string();
      }
    }
  }
  return cfg;
}

std::shared_ptr<cir::video::GstVideoSource> MainWindow::channelVideo(int channelIdx) const {
  if (channelIdx < 0 || channelIdx >= (int)m_videos.size()) return nullptr;
  const auto& v = m_videos[(size_t)channelIdx];
  if (!v || !v->IsRunning()) return nullptr;
  return v;
}

std::vector<std::shared_ptr<cir::video::GstVideoSource>> MainWindow::channelVideos() const {
  std::vector<std::shared_ptr<cir::video::GstVideoSource>> out;
  out.reserve(m_project.channels.size());
  for (int i = 0; i < (int)m_project.channels.size(); ++i) {
    out.push_back(channelVideo(i));
  }
  return out;
}

std::shared_ptr<cir::video::GstVideoSource> MainWindow::primaryVideo() const {
  for (int i = 0; i < (int)m_videos.size(); ++i) {
    if (auto v = channelVideo(i)) return v;
  }
  return nullptr;
}

bool MainWindow::anyVideoRunning() const {
  return (bool)primaryVideo();
}

void MainWindow::ensureVideoSlots() {
  if ((int)m_videos.size() == (int)m_project.channels.size()) return;

  if ((int)m_videos.size() > (int)m_project.channels.size()) {
    for (int i = (int)m_project.channels.size(); i < (int)m_videos.size(); ++i) {
      if (m_videos[(size_t)i]) m_videos[(size_t)i]->Stop();
    }
  }

  m_videos.resize(m_project.channels.size());
  m_lastFrames.resize(m_project.channels.size(), 0);
  m_noFrameStreak.resize(m_project.channels.size(), 0);
}

void MainWindow::onVideoStart() {
  applyOutputBindingsToWindows();
  auto cfg = currentSourceConfig();
  if (cfg.type == cir::video::SourceType::TestPattern) {
    // Stop pipeline if running, switch all views to test pattern
    onVideoStop();
    for (int i=0; i<m_tabs->count(); ++i) {
      auto* view = qobject_cast<WarpView*>(m_tabs->widget(i));
      if (view) view->setTestPatternEnabled(true);
    }
    for (auto& w : m_outputWindows) {
      if (w && w->view()) w->view()->setTestPatternEnabled(true);
    }
    if (m_multiPreview) {
      m_multiPreview->setVideoSources({});
      m_multiPreview->setTestPatternEnabled(true);
    }
    setVideoStatus("test pattern");
    logLine(cir::LogLevel::Info, "Video source set to test pattern");
    return;
  }

  ensureVideoSlots();
  if (m_project.channels.empty()) {
    QMessageBox::warning(
      this,
      "Video",
      "Project has no channels.\n\n"
      "Go to the Outputs tab:\n"
      "1) Click Open Project... (or Load 3-USB Sample)\n"
      "2) Set Video URI per channel\n"
      "3) Press Start again.");
    return;
  }

  std::vector<int> started;
  std::vector<std::string> failed;
  std::unordered_map<std::string, std::shared_ptr<cir::video::GstVideoSource>> sharedUsb;
  for (int i = 0; i < (int)m_project.channels.size(); ++i) {
    if (!m_runtimeEnabled.empty() && !m_runtimeEnabled[(size_t)i]) continue;

    auto chCfg = sourceConfigForChannel(i);
    std::string sharedKey;
    if (chCfg.type == cir::video::SourceType::USB) {
      const auto& channel = m_project.channels[(size_t)i];
      const std::string resolved = channel.video_input.uri_or_path.empty()
        ? resolveUsbDeviceOrFallback(chCfg.uri_or_path)
        : normalizeV4l2Device(chCfg.uri_or_path);
      if (resolved != chCfg.uri_or_path) {
        logLine(cir::LogLevel::Warning,
                "USB uri remapped for ch=" + m_project.channels[(size_t)i].id +
                " from=" + chCfg.uri_or_path + " to=" + resolved);
      }
      chCfg.uri_or_path = resolved;
      sharedKey = "usb://" + chCfg.uri_or_path;
      auto it = sharedUsb.find(sharedKey);
      if (it != sharedUsb.end() && it->second && it->second->IsRunning()) {
        m_videos[(size_t)i] = it->second;
        started.push_back(i);
        logLine(cir::LogLevel::Info,
                "GStreamer shared stream ch=" + m_project.channels[(size_t)i].id +
                " src=" + chCfg.uri_or_path);
        continue;
      }
    }
    const auto chCandidates = buildStartCandidates(chCfg);

    if (!m_videos[(size_t)i]) {
      m_videos[(size_t)i] = std::make_shared<cir::video::GstVideoSource>();
    } else {
      m_videos[(size_t)i]->Stop();
    }

    bool ok = false;
    std::string usedPipeline;
    std::string lastErr = "No valid pipeline for the selected source";
    for (size_t c = 0; c < chCandidates.size(); ++c) {
      const auto& cand = chCandidates[c];
      std::string err;
      if (!m_videos[(size_t)i]->Start(cand, &err)) {
        lastErr = "candidate#" + std::to_string(c) + " start-failed: " + err;
        continue;
      }
      // Some UVC cameras take a few seconds to deliver their first native frame.
      const int firstFrameTimeout = chCfg.type == cir::video::SourceType::File ? 2000 : (c < 2 ? 3200 : 1200);
      if ((chCfg.type == cir::video::SourceType::USB || chCfg.type == cir::video::SourceType::File) &&
          !waitForFirstFrame(m_videos[(size_t)i], firstFrameTimeout, err)) {
        m_videos[(size_t)i]->Stop();
        lastErr = "candidate#" + std::to_string(c) + " " + (err.empty() ? "no-frame-after-start" : err);
        continue;
      }
      ok = true;
      usedPipeline = cand;
      break;
    }

    if (!ok) {
      const std::string chId = m_project.channels[(size_t)i].id;
      const std::string detail = "channel=" + chId + " uri=" + chCfg.uri_or_path + " err=" + lastErr;
      logLine(cir::LogLevel::Error, "GStreamer start failed: " + detail);
      failed.push_back(detail);
      continue;
    }
    started.push_back(i);
    logLine(cir::LogLevel::Info, "GStreamer started ch=" + m_project.channels[(size_t)i].id + ": " + usedPipeline);
    if (!sharedKey.empty()) {
      sharedUsb[sharedKey] = m_videos[(size_t)i];
    }
    if (!chCandidates.empty() && usedPipeline != chCandidates.front()) {
      logLine(cir::LogLevel::Warning,
              "GStreamer fallback pipeline used ch=" + m_project.channels[(size_t)i].id);
    }
  }

  if (started.empty()) {
    QString msg = "No enabled channel could be started.";
    if (!failed.empty()) {
      msg += "\n\nLast error:\n";
      msg += QString::fromStdString(failed.back());
    }
    QMessageBox::warning(this, "Video", msg);
    setVideoStatus(failed.empty() ? "stopped" : "error");
    return;
  }

  if (!failed.empty()) {
    statusBar()->showMessage(
      QString("Started %1 stream(s), %2 failed. Check logs/runtime_player.log for details.")
        .arg((int)started.size())
        .arg((int)failed.size()),
      10000);
  }

  int enabledChannels = 0;
  for (int i = 0; i < (int)m_project.channels.size(); ++i) {
    if (!m_runtimeEnabled.empty() && !m_runtimeEnabled[(size_t)i]) continue;
    ++enabledChannels;
  }
  const int uniqueLive = countUniqueRunningSources(m_videos);

  if (started.size() > 1 && uniqueLive == 1) {
    statusBar()->showMessage(
      QString("One camera shared by %1 outputs").arg(started.size()), 9000);
  } else if (enabledChannels >= 2 && uniqueLive < 2) {
    logLine(cir::LogLevel::Warning, "Only one output could start from the enabled channels.");
  }

  // Switch all views to video input
  for (int i = 0; i < (int)m_project.channels.size(); ++i) {
    const int tabIdx = channelToTabIndex(i);
    if (tabIdx < 0 || tabIdx >= m_tabs->count()) continue;
    auto* view = qobject_cast<WarpView*>(m_tabs->widget(tabIdx));
    if (!view) continue;
    auto live = channelVideo(i);
    view->setVideoSource(live);
    view->setTestPatternEnabled(false);
  }
  for (auto& w : m_outputWindows) {
    if (!w || !w->view()) continue;
    const int idx = w->channelIndex();
    if (idx >= 0 && idx < (int)m_project.channels.size()) {
      auto live = channelVideo(idx);
      w->view()->setVideoSource(live);
      w->view()->setTestPatternEnabled(false);
    }
  }
  if (m_multiPreview) {
    auto videos = channelVideos();
    m_multiPreview->setVideoSources(videos);
    m_multiPreview->setTestPatternEnabled(uniqueLive == 0);
  }

  m_btnStart->setEnabled(false);
  m_btnStop->setEnabled(true);
  setVideoStatus(QString("running (%1 channel links, %2 unique streams)").arg((int)started.size()).arg(uniqueLive));
  for (size_t i = 0; i < m_videos.size(); ++i) {
    m_lastFrames[i] = m_videos[i] ? m_videos[i]->FramesReceived() : 0;
  }
  m_fpsElapsed.start();
  std::fill(m_noFrameStreak.begin(), m_noFrameStreak.end(), 0);
}

void MainWindow::onVideoStop() {
  for (auto& v : m_videos) {
    if (v) v->Stop();
  }
  m_fpsElapsed.invalidate();
  std::fill(m_lastFrames.begin(), m_lastFrames.end(), 0);
  std::fill(m_noFrameStreak.begin(), m_noFrameStreak.end(), 0);
  logLine(cir::LogLevel::Info, "GStreamer stopped");
  m_btnStart->setEnabled(true);
  m_btnStop->setEnabled(false);
  setVideoStatus("stopped");
  m_fpsLabel->setText("FPS: -");
  for (int i = 0; i < m_tabs->count(); ++i) {
    if (auto* view = qobject_cast<WarpView*>(m_tabs->widget(i))) {
      view->setForcePatternFallback(false);
      view->setTestPatternEnabled(true);
    }
  }
  for (auto& window : m_outputWindows) {
    if (window && window->view()) {
      window->view()->setForcePatternFallback(false);
      window->view()->setTestPatternEnabled(true);
    }
  }
  if (m_multiPreview) {
    m_multiPreview->setVideoSources({});
    m_multiPreview->setTestPatternEnabled(true);
  }
}

void MainWindow::onOpenOutputs() {
  if (!m_projectDir.has_value() || m_project.channels.empty()) {
    QMessageBox::information(this, "Outputs", "Open a project first.");
    return;
  }
  if ((int)m_runtimeEnabled.size() != (int)m_project.channels.size()) {
    m_runtimeEnabled.assign(m_project.channels.size(), true);
  }

  // Ensure vector sized
  if ((int)m_outputWindows.size() != (int)m_project.channels.size()) {
    m_outputWindows.clear();
    m_outputWindows.resize(m_project.channels.size());
  }

  // Apply latest UI->project bindings before opening
  applyOutputBindingsToWindows();

  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    if (m_outputWindows[i]) continue;

    auto w = std::make_unique<ChannelOutputWindow>();
    w->setChannelIndex(i);

    // Configure view with current channel resources
    w->configure(*m_projectDir, m_project.channels[i], channelVideo(i), m_globalBrightnessValue);
    if (w->view()) {
      w->view()->setChannelEnabled(m_runtimeEnabled[i]);
      w->view()->setTestPatternEnabled(!anyVideoRunning());
    }
    const bool testPattern = (m_sourceType && m_sourceType->currentData().toInt() == (int)cir::video::SourceType::TestPattern);
    if (testPattern) {
      w->view()->setTestPatternEnabled(true);
      w->view()->setVideoSource(nullptr);
    }

    connect(w.get(), &ChannelOutputWindow::windowClosed, this, &MainWindow::onOutputWindowClosed);

    w->show();
    m_outputWindows[i] = std::move(w);
  }
  arrangeWindowedOutputs();
}

void MainWindow::arrangeWindowedOutputs() {
  if (!m_project.preview_horizontal_overlap || m_outputWindows.size() < 2 || !screen()) return;
  for (const auto& channel : m_project.channels) {
    if (channel.output.fullscreen || channel.output.screen_index >= 0) return;
  }

  const auto area = screen()->availableGeometry().adjusted(12, 12, -12, -12);
  const int count = static_cast<int>(m_outputWindows.size());
  const int columns = std::min(count, std::max(1, area.width() / 240));
  const int rows = (count + columns - 1) / columns;
  const int cellWidth = area.width() / columns;
  const int cellHeight = area.height() / rows;
  for (int i = 0; i < count; ++i) {
    auto& window = m_outputWindows[i];
    if (!window) continue;
    const auto& output = m_project.channels[i].output;
    const QSize slot(std::max(1, cellWidth - 16), std::max(1, cellHeight - 48));
    const QSize size = QSize(output.width, output.height).scaled(slot, Qt::KeepAspectRatio);
    window->resize(size);
    window->move(area.x() + (i % columns) * cellWidth + (cellWidth - size.width()) / 2,
                 area.y() + (i / columns) * cellHeight + 20);
  }
}

void MainWindow::onCloseOutputs() {
  for (auto& w : m_outputWindows) {
    if (w) {
      w->close();
      w.reset();
    }
  }
}

void MainWindow::onOutputsTableChanged() {
  applyOutputBindingsToWindows();
}

void MainWindow::onOutputWindowClosed(int channelIndex) {
  if (channelIndex >= 0 && channelIndex < (int)m_outputWindows.size()) {
    if (auto* window = m_outputWindows[channelIndex].release()) window->deleteLater();
  }
}

void MainWindow::onSaveOutputLayoutToProject() {
  if (!m_projectDir.has_value()) {
    QMessageBox::information(this, "Save", "No project loaded.");
    return;
  }
  applyOutputBindingsToWindows();

  try {
    cir::ProjectIO::SaveToDir(*m_projectDir, m_project);
    statusBar()->showMessage("Saved output layout to project.cir.json", 5000);
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Save failed", e.what());
  }
}

void MainWindow::onMeshEditorChannelChanged(int idx) {
  setMeshEditorChannel(idx);
}

void MainWindow::onMeshEditorMeshEdited(const cir::Mesh& mesh) {
  if (!m_meshEditChannel) return;
  const int chIdx = m_meshEditChannel->currentIndex();
  if (chIdx < 0 || chIdx >= (int)m_channelMeshes.size()) return;

  m_channelMeshes[(size_t)chIdx] = mesh;

  if (sender() != m_meshEdit2D && m_meshEdit2D) {
    m_meshEdit2D->setMesh(mesh);
  }
  if (sender() != m_meshEdit3D && m_meshEdit3D) {
    m_meshEdit3D->setMesh(mesh);
  }

  const int tabIdx = channelToTabIndex(chIdx);
  if (tabIdx >= 0 && tabIdx < m_tabs->count()) {
    if (auto* view = qobject_cast<WarpView*>(m_tabs->widget(tabIdx))) {
      view->setMesh(mesh);
    }
  }

  if (chIdx >= 0 && chIdx < (int)m_outputWindows.size()) {
    if (m_outputWindows[chIdx] && m_outputWindows[chIdx]->view()) {
      m_outputWindows[chIdx]->view()->setMesh(mesh);
    }
  }
}

void MainWindow::onMeshEditorSave() {
  if (!m_projectDir.has_value()) {
    QMessageBox::information(this, "Save Mesh", "No project loaded.");
    return;
  }
  if (!m_meshEditChannel) return;
  const int chIdx = m_meshEditChannel->currentIndex();
  if (chIdx < 0 || chIdx >= (int)m_project.channels.size()) return;

  const auto meshPath = *m_projectDir / m_project.channels[chIdx].mesh.path;
  try {
    cir::MeshIO::Save(meshPath, m_channelMeshes[(size_t)chIdx]);
    statusBar()->showMessage("Mesh saved: " + QString::fromStdString(meshPath.string()), 4000);
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Save Mesh failed", e.what());
  }
}

void MainWindow::onMeshEditorReload() {
  if (!m_projectDir.has_value()) {
    QMessageBox::information(this, "Reload Mesh", "No project loaded.");
    return;
  }
  if (!m_meshEditChannel) return;
  const int chIdx = m_meshEditChannel->currentIndex();
  if (chIdx < 0 || chIdx >= (int)m_project.channels.size()) return;

  const auto meshPath = *m_projectDir / m_project.channels[chIdx].mesh.path;
  try {
    const auto mesh = cir::MeshIO::Load(meshPath);
    if (chIdx >= 0 && chIdx < (int)m_channelMeshes.size()) {
      m_channelMeshes[(size_t)chIdx] = mesh;
    }
    setMeshEditorChannel(chIdx);
    const int tabIdx = channelToTabIndex(chIdx);
    if (tabIdx >= 0 && tabIdx < m_tabs->count()) {
      if (auto* view = qobject_cast<WarpView*>(m_tabs->widget(tabIdx))) {
        view->setMesh(mesh);
      }
    }
    if (chIdx >= 0 && chIdx < (int)m_outputWindows.size()) {
      if (m_outputWindows[chIdx] && m_outputWindows[chIdx]->view()) {
        m_outputWindows[chIdx]->view()->setMesh(mesh);
      }
    }
    statusBar()->showMessage("Mesh reloaded: " + QString::fromStdString(meshPath.string()), 3000);
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Reload Mesh failed", e.what());
  }
}


void MainWindow::onUpdateFpsTick() {
  if (!anyVideoRunning() || !m_fpsElapsed.isValid()) return;
  const auto elapsedMs = m_fpsElapsed.restart();
  if (elapsedMs <= 0) return;
  ensureVideoSlots();

  double fpsSum = 0.0;
  double latSumMs = 0.0;
  uint64_t dropSum = 0;
  int running = 0;
  std::unordered_set<const cir::video::GstVideoSource*> counted;

  for (int i = 0; i < (int)m_videos.size(); ++i) {
    auto src = channelVideo(i);
    if (!src) continue;
    if (i >= (int)m_lastFrames.size()) m_lastFrames.resize(i + 1, 0);
    if (i >= (int)m_noFrameStreak.size()) m_noFrameStreak.resize(i + 1, 0);

    const uint64_t frames = src->FramesReceived();
    const uint64_t previous = m_lastFrames[(size_t)i];
    const uint64_t delta = frames >= previous ? frames - previous : frames;
    m_lastFrames[(size_t)i] = frames;
    ++running;
    if (!counted.insert(src.get()).second) continue;
    fpsSum += static_cast<double>(delta) * 1000.0 / elapsedMs;

    const auto stats = src->GetStats();
    latSumMs += stats.avg_latency_ms;
    dropSum += stats.frames_dropped;

    std::string msg;
    const std::string chId = (i >= 0 && i < (int)m_project.channels.size())
      ? m_project.channels[(size_t)i].id
      : ("ch" + std::to_string(i));
    while (src->PopLastError(&msg)) {
      logLine(cir::LogLevel::Error, "GStreamer ch=" + chId + ": " + msg);
      statusBar()->showMessage(QString("GStreamer error (%1): %2")
                                 .arg(QString::fromStdString(chId))
                                 .arg(QString::fromStdString(msg)), 10000);
    }
    while (src->PopLastWarning(&msg)) {
      logLine(cir::LogLevel::Warning, "GStreamer ch=" + chId + ": " + msg);
      statusBar()->showMessage(QString("GStreamer warning (%1): %2")
                                 .arg(QString::fromStdString(chId))
                                 .arg(QString::fromStdString(msg)), 8000);
    }

    if (frames == 0) {
      m_noFrameStreak[(size_t)i] += 1;
      if (m_noFrameStreak[(size_t)i] == 4) {
        const std::string uri = (i >= 0 && i < (int)m_project.channels.size())
          ? m_project.channels[(size_t)i].video_input.uri_or_path
          : std::string{};
        std::ostringstream ss;
        ss << "No frames received yet: channel=" << chId
           << " source_uri=" << uri
           << " source_type=" << (int)currentSourceConfig().type
           << " (check source type/caps/device permissions)";
        logLine(cir::LogLevel::Warning, ss.str());
        statusBar()->showMessage(
          QString("Channel %1 started but no frames yet. Check URI/source type/caps.")
            .arg(QString::fromStdString(chId)),
          12000);
      }
    } else {
      m_noFrameStreak[(size_t)i] = 0;
    }

  }

  const double latAvg = counted.empty() ? 0.0 : latSumMs / counted.size();
  m_fpsLabel->setText(QString("FPS(sum): %1 | Lat(avg): %2 ms | Drop(sum): %3 | Links: %4 | Unique: %5")
                        .arg(fpsSum, 0, 'f', 1)
                        .arg(latAvg, 0, 'f', 1)
                        .arg(dropSum)
                        .arg(running)
                        .arg(counted.size()));
}

void MainWindow::onRenderTick() {
  // Keep all views repainting. This ensures video appears live even when no UI interaction happens.
  // We only repaint when either test-pattern is active or a video source is running.
  const bool runningVideo = anyVideoRunning();
  const bool testPattern = (m_sourceType && m_sourceType->currentData().toInt() == (int)cir::video::SourceType::TestPattern);

  if (!runningVideo && !testPattern) return;

  // Tabbed preview views
  for (int i=0; i<m_tabs->count(); ++i) {
    if (auto* v = qobject_cast<WarpView*>(m_tabs->widget(i))) {
      v->update();
    }
  }

  // Output windows
  for (auto& w : m_outputWindows) {
    if (w && w->view()) w->view()->update();
  }
}


void MainWindow::onOpenProject() {
  // Prefer selecting project.cir.json directly to avoid directory-picker confusion.
  const QString jsonPath = QFileDialog::getOpenFileName(
    this,
    "Open project.cir.json",
    QString(),
    "CIR Project JSON (project.cir.json);;JSON Files (*.json);;All Files (*)");

  if (!jsonPath.isEmpty()) {
    try {
      loadProjectDir(toFs(jsonPath));
      statusBar()->showMessage("Opened: " + jsonPath, 5000);
    } catch (const std::exception& e) {
      QMessageBox::critical(this, "Open failed", e.what());
    }
    return;
  }

  // Fallback: open .cir directory.
  const QString dir = QFileDialog::getExistingDirectory(this, "Open Project Folder (.cir)");
  if (dir.isEmpty()) return;
  try {
    loadProjectDir(toFs(dir));
    statusBar()->showMessage("Opened: " + dir, 5000);
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Open failed", e.what());
  }
}

void MainWindow::onReloadProject() {
  if (!m_projectDir.has_value()) return;
  try {
    loadProjectDir(*m_projectDir);
    statusBar()->showMessage("Reloaded", 2000);
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Reload failed", e.what());
  }
}

void MainWindow::loadProjectDir(const std::filesystem::path& dir) {
  const auto resolved = resolveProjectDir(dir);
  if (!resolved.has_value()) {
    throw std::runtime_error(
      "Invalid project path: " + dir.string() +
      "\nSelect a .cir folder that contains project.cir.json.");
  }

  auto project = cir::ProjectIO::LoadFromDir(*resolved);
  if (m_projectDir != resolved) m_previewLayout->setCurrentIndex(m_previewLayout->findData(false));
  const bool sameInputs = m_projectDir == resolved &&
      std::equal(m_project.channels.begin(), m_project.channels.end(),
                 project.channels.begin(), project.channels.end(),
                 [](const cir::Channel& previous, const cir::Channel& next) {
                   return previous.id == next.id &&
                          previous.video_input.uri_or_path == next.video_input.uri_or_path;
                 });
  if (!sameInputs) onVideoStop();
  m_projectDir = *resolved;
  m_project = std::move(project);

  rebuildViewsFromProject();
  rebuildOutputsUi();

  initLogForProject();
  logLine(cir::LogLevel::Info, "Loaded project: " + resolved->string());

  m_projectLabel->setText(QString::fromStdString(m_project.project_name));
  m_projectLabel->setToolTip(QString::fromStdString(resolved->string()));
  statusBar()->showMessage("Project loaded", 2500);
  setWindowTitle(QString("calibration_ir - runtime_player - %1").arg(QString::fromStdString(resolved->string())));

  if (m_watchFiles) {
    refreshWatcherPaths();
  }
}

void MainWindow::rebuildViewsFromProject() {
  const auto currentTab = m_tabs->tabText(m_tabs->currentIndex());
  // Clear tabs
  for (int i = m_tabs->count() - 1; i >= 0; --i) {
    QWidget* w = m_tabs->widget(i);
    m_tabs->removeTab(i);
    if (w != m_multiTab && w != m_meshEditTab && w != m_outputsTab) delete w;
  }

  if (m_multiTab) m_tabs->addTab(m_multiTab, "Multi Preview");
  if (m_meshEditTab) m_tabs->addTab(m_meshEditTab, "Mesh Editor 3D");
  if (m_outputsTab) m_tabs->addTab(m_outputsTab, "Outputs");

  if (!m_projectDir.has_value()) return;
  if (m_project.channels.empty()) {
    throw std::runtime_error("Project has no channels");
  }

  if ((int)m_runtimeEnabled.size() != (int)m_project.channels.size()) {
    m_runtimeEnabled.assign(m_project.channels.size(), true);
  }
  ensureVideoSlots();
  m_channelMeshes.clear();
  m_channelMeshes.resize(m_project.channels.size());

  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    const auto& ch = m_project.channels[i];
    auto* view = new WarpView(m_tabs);

    // Provide video source
    view->setVideoSource(channelVideo(i));
    view->setTestPatternEnabled(!anyVideoRunning());

    // Mesh
    const auto meshPath = *m_projectDir / ch.mesh.path;
    if (!std::filesystem::exists(meshPath)) {
      cir::MeshGenerator::GenerateAndSaveDefault(*m_projectDir, m_project, ch);
    }
    const auto mesh = cir::MeshIO::Load(meshPath);
    view->setMesh(mesh);
    m_channelMeshes[(size_t)i] = mesh;

    // Blend (optional)
    view->setBlendMode(toBlendMode(ch.blend.mode), ch.blend.mb_low_lod, ch.blend.mb_high_sharpness, ch.blend.poisson_mix);
    if (!ch.blend.path.empty()) {
      auto blendPath = *m_projectDir / ch.blend.path;
      if (std::filesystem::exists(blendPath)) {
        QImage mask(QString::fromStdString(blendPath.string()));
        if (!mask.isNull()) view->setBlendMask(mask);
      }
    }
    view->setBlendGamma(ch.blend.gamma);

    // Black (optional)
    if (!ch.black.mask_path.empty()) {
      auto blackPath = *m_projectDir / ch.black.mask_path;
      if (std::filesystem::exists(blackPath)) {
        QImage mask(QString::fromStdString(blackPath.string()));
        if (!mask.isNull()) view->setBlackMask(mask);
      }
    }
    view->setBlackLift(ch.black.lift);

    // Photometric gain map (phase 7)
    if (ch.photo.enabled && !ch.photo.gain_path.empty()) {
      auto gainPath = *m_projectDir / ch.photo.gain_path;
      if (std::filesystem::exists(gainPath)) {
        QImage gain(QString::fromStdString(gainPath.string()));
        if (!gain.isNull()) view->setGainMap(gain, ch.photo.gain_min, ch.photo.gain_max, true);
      }
    } else {
      view->clearGainMap();
    }

    // Color correction (phase 7)
    if (ch.color.enabled) {
      view->setColorCorrection(ch.color.M, ch.color.offset, true);
    } else {
      view->clearColorCorrection();
    }

    view->setBrightness(m_globalBrightnessValue);
    view->setChannelEnabled(m_runtimeEnabled[i]);

    m_tabs->addTab(view, QString::fromStdString(ch.id));
  }

  for (int i = 0; i < m_tabs->count(); ++i) {
    if (m_tabs->tabText(i) == currentTab) {
      m_tabs->setCurrentIndex(i);
      break;
    }
  }

  refreshControlsFromCurrent();
  refreshMultiPreview();
  refreshMeshEditorChannels();

  // Reconfigure existing output windows
  if (m_projectDir.has_value()) {
    if ((int)m_outputWindows.size() != (int)m_project.channels.size()) {
      m_outputWindows.clear();
      m_outputWindows.resize(m_project.channels.size());
    }
    for (int i=0; i<(int)m_project.channels.size(); ++i) {
      if (m_outputWindows[i]) {
        m_outputWindows[i]->configure(*m_projectDir, m_project.channels[i], channelVideo(i), m_globalBrightnessValue);
        if (m_outputWindows[i]->view()) {
          m_outputWindows[i]->view()->setChannelEnabled(m_runtimeEnabled[i]);
          m_outputWindows[i]->view()->setTestPatternEnabled(!anyVideoRunning());
        }
      }
    }
  }
}

void MainWindow::rebuildOutputsUi() {
  if (!m_outputsTable) return;

  m_outputsTable->blockSignals(true);
  m_outputsTable->setRowCount(0);

  if (m_project.channels.empty()) {
    m_outputsTable->setRowCount(1);
    m_outputsTable->setItem(0, 0, new QTableWidgetItem("No channels loaded. Click 'Open Project...' or 'Load 3-USB Sample'."));
    for (int c = 1; c < m_outputsTable->columnCount(); ++c) {
      m_outputsTable->setItem(0, c, new QTableWidgetItem("-"));
    }
    if (m_btnOpenOutputs) m_btnOpenOutputs->setEnabled(false);
    if (m_btnCloseOutputs) m_btnCloseOutputs->setEnabled(false);
    if (m_btnSaveOutputLayout) m_btnSaveOutputLayout->setEnabled(false);
    m_outputsTable->blockSignals(false);
    return;
  }

  if (m_btnOpenOutputs) m_btnOpenOutputs->setEnabled(true);
  if (m_btnCloseOutputs) m_btnCloseOutputs->setEnabled(true);
  if (m_btnSaveOutputLayout) m_btnSaveOutputLayout->setEnabled(true);

  const int screenCount = QGuiApplication::screens().size();

  m_outputsTable->setRowCount((int)m_project.channels.size());
  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    const auto& ch = m_project.channels[i];

    // Channel name
    auto* nameItem = new QTableWidgetItem(QString::fromStdString(ch.id));
    m_outputsTable->setItem(i, 0, nameItem);

    // Enabled (runtime)
    if ((int)m_runtimeEnabled.size() != (int)m_project.channels.size()) {
      m_runtimeEnabled.assign(m_project.channels.size(), true);
    }
    auto* en = new QCheckBox(m_outputsTable);
    en->setChecked(m_runtimeEnabled[i]);
    m_outputsTable->setCellWidget(i, 1, en);

    // Screen index
    auto* spin = new QSpinBox(m_outputsTable);
    spin->setRange(-1, std::max({0, screenCount - 1, ch.output.screen_index}));
    spin->setValue(ch.output.screen_index);
    spin->setToolTip("Bind this channel window to a specific QScreen index.\n-1 = do not auto-place.");
    m_outputsTable->setCellWidget(i, 2, spin);

    // Fullscreen
    auto* fs = new QCheckBox(m_outputsTable);
    fs->setChecked(ch.output.fullscreen);
    m_outputsTable->setCellWidget(i, 3, fs);

    auto* uri = new QLineEdit(m_outputsTable);
    uri->setText(QString::fromStdString(ch.video_input.uri_or_path));
    uri->setPlaceholderText("/dev/video0 | rtsp://... | /path/file");
    uri->setClearButtonEnabled(true);
    uri->setToolTip(uri->text());
    connect(uri, &QLineEdit::textChanged, uri, [uri](const QString& t) { uri->setToolTip(t); });
    m_outputsTable->setCellWidget(i, 4, uri);

    connect(spin, qOverload<int>(&QSpinBox::valueChanged), this, &MainWindow::onOutputsTableChanged);
    connect(en, &QCheckBox::stateChanged, this, &MainWindow::onOutputsTableChanged);
    connect(fs, &QCheckBox::stateChanged, this, &MainWindow::onOutputsTableChanged);
    // Applying output bindings on every keystroke can steal focus from the editor
    // (especially when fullscreen windows are open). Commit URI on edit finish.
    connect(uri, &QLineEdit::editingFinished, this, &MainWindow::onOutputsTableChanged);
  }

  m_outputsTable->blockSignals(false);
}

void MainWindow::applyOutputBindingsToWindows() {
  if (!m_outputsTable) return;
  if ((int)m_runtimeEnabled.size() != (int)m_project.channels.size()) {
    m_runtimeEnabled.assign(m_project.channels.size(), true);
  }

  // Apply UI -> project (runtime)
  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    auto* en = qobject_cast<QCheckBox*>(m_outputsTable->cellWidget(i, 1));
    auto* spin = qobject_cast<QSpinBox*>(m_outputsTable->cellWidget(i, 2));
    auto* fs = qobject_cast<QCheckBox*>(m_outputsTable->cellWidget(i, 3));
    auto* uri = qobject_cast<QLineEdit*>(m_outputsTable->cellWidget(i, 4));
    if (en) m_runtimeEnabled[i] = en->isChecked();
    if (spin) m_project.channels[i].output.screen_index = spin->value();
    if (fs) m_project.channels[i].output.fullscreen = fs->isChecked();
    if (uri) m_project.channels[i].video_input.uri_or_path = uri->text().toStdString();
  }

  // Apply bindings to existing output windows
  // Apply enabled state to preview views
  for (int i = 0; i < (int)m_runtimeEnabled.size(); ++i) {
    const int tabIdx = channelToTabIndex(i);
    if (tabIdx < 0 || tabIdx >= m_tabs->count()) continue;
    if (auto* v = qobject_cast<WarpView*>(m_tabs->widget(tabIdx))) {
      v->setChannelEnabled(m_runtimeEnabled[(size_t)i]);
    }
  }

  for (int i=0; i<(int)m_outputWindows.size(); ++i) {
    if (m_outputWindows[i]) {
      m_outputWindows[i]->applyOutputBinding(m_project.channels[i].output);
      if (m_outputWindows[i]->view()) m_outputWindows[i]->view()->setChannelEnabled(m_runtimeEnabled[i]);
    }
  }

  if (m_multiPreview) {
    m_multiPreview->updateChannels(m_project.channels, m_runtimeEnabled);
  }
}


WarpView* MainWindow::currentView() const {
  return qobject_cast<WarpView*>(m_tabs->currentWidget());
}

void MainWindow::onTabChanged(int) { refreshControlsFromCurrent(); }

void MainWindow::refreshControlsFromCurrent() {
  auto* v = currentView();
  if (!v) return;

  QSignalBlocker b1(m_blendGamma);
  QSignalBlocker b2(m_blackLift);
  QSignalBlocker b3(m_channelEnabled);
  QSignalBlocker b4(m_blendMode);
  QSignalBlocker b5(m_mbLowLod);
  QSignalBlocker b6(m_mbHighSharpness);
  QSignalBlocker b7(m_poissonMix);

  m_globalBrightness->setValue(m_globalBrightnessValue);
  m_blendGamma->setValue(v->blendGamma());
  m_blackLift->setValue(v->blackLift());
  m_channelEnabled->setChecked(v->channelEnabled());

  int modeIdx = 0;
  switch (v->blendMode()) {
    case WarpView::BlendMode::MultiBand: modeIdx = 1; break;
    case WarpView::BlendMode::Poisson: modeIdx = 2; break;
    case WarpView::BlendMode::Simple:
    default: modeIdx = 0; break;
  }
  m_blendMode->setCurrentIndex(modeIdx);
  m_mbLowLod->setValue(v->blendMbLowLod());
  m_mbHighSharpness->setValue(v->blendMbHighSharpness());
  m_poissonMix->setValue(v->blendPoissonMix());

  updateBlendModeUi();
}

void MainWindow::applyControlsToCurrent() {
  const int idx = m_tabs->currentIndex();
  const int chIdx = tabIndexToChannel(idx);
  if (chIdx < 0 || chIdx >= (int)m_project.channels.size()) return;

  if ((int)m_runtimeEnabled.size() != (int)m_project.channels.size()) {
    m_runtimeEnabled.assign(m_project.channels.size(), true);
  }
  m_runtimeEnabled[chIdx] = m_channelEnabled->isChecked();

  // Update in-memory project values (runtime override)
  m_project.channels[chIdx].blend.gamma = (float)m_blendGamma->value();
  const int modeIdx = m_blendMode->currentIndex();
  m_project.channels[chIdx].blend.mode = (modeIdx == 1 ? "multiband" : modeIdx == 2 ? "poisson" : "simple");
  m_project.channels[chIdx].blend.mb_low_lod = (float)m_mbLowLod->value();
  m_project.channels[chIdx].blend.mb_high_sharpness = (float)m_mbHighSharpness->value();
  m_project.channels[chIdx].blend.poisson_mix = (float)m_poissonMix->value();
  m_project.channels[chIdx].black.lift = (float)m_blackLift->value();

  auto* v = currentView();
  if (v) {
    v->setBrightness(m_globalBrightnessValue);
    v->setBlendGamma(m_project.channels[chIdx].blend.gamma);
    WarpView::BlendMode mode = WarpView::BlendMode::Simple;
    if (modeIdx == 1) mode = WarpView::BlendMode::MultiBand;
    else if (modeIdx == 2) mode = WarpView::BlendMode::Poisson;
    v->setBlendMode(mode,
                    m_project.channels[chIdx].blend.mb_low_lod,
                    m_project.channels[chIdx].blend.mb_high_sharpness,
                    m_project.channels[chIdx].blend.poisson_mix);
    v->setBlackLift(m_project.channels[chIdx].black.lift);
    v->setChannelEnabled(m_runtimeEnabled[chIdx]);
  }

  // Mirror to output window for this channel, if open
  if (chIdx >= 0 && chIdx < (int)m_outputWindows.size() && m_outputWindows[chIdx] && m_outputWindows[chIdx]->view()) {
    auto* ov = m_outputWindows[chIdx]->view();
    ov->setBrightness(m_globalBrightnessValue);
    ov->setBlendGamma(m_project.channels[chIdx].blend.gamma);
    WarpView::BlendMode mode = WarpView::BlendMode::Simple;
    if (modeIdx == 1) mode = WarpView::BlendMode::MultiBand;
    else if (modeIdx == 2) mode = WarpView::BlendMode::Poisson;
    ov->setBlendMode(mode,
                     m_project.channels[chIdx].blend.mb_low_lod,
                     m_project.channels[chIdx].blend.mb_high_sharpness,
                     m_project.channels[chIdx].blend.poisson_mix);
    ov->setBlackLift(m_project.channels[chIdx].black.lift);
    ov->setChannelEnabled(m_runtimeEnabled[chIdx]);
  }

  if (m_multiPreview) {
    m_multiPreview->updateChannels(m_project.channels, m_runtimeEnabled);
  }
}

void MainWindow::updateBlendModeUi() {
  if (!m_blendMode || !m_mbLowLod || !m_mbHighSharpness || !m_poissonMix) return;
  const int modeIdx = m_blendMode->currentIndex();
  const bool isMultiBand = modeIdx == 1;
  const bool isPoisson = modeIdx == 2;
  m_mbLowLod->setEnabled(isMultiBand);
  m_mbHighSharpness->setEnabled(isMultiBand);
  m_poissonMix->setEnabled(isPoisson);
}


void MainWindow::onGlobalBrightnessChanged(double v) {
  m_globalBrightnessValue = (float)v;

  // Apply to all preview tabs
  for (int i = 0; i < m_tabs->count(); ++i) {
    auto* view = qobject_cast<WarpView*>(m_tabs->widget(i));
    if (view) view->setBrightness(m_globalBrightnessValue);
  }

  // Apply to all output windows
  for (auto& w : m_outputWindows) {
    if (w && w->view()) w->view()->setBrightness(m_globalBrightnessValue);
  }

  if (m_multiPreview) m_multiPreview->setGlobalBrightness(m_globalBrightnessValue);
}


void MainWindow::onBlendGammaChanged(double) { applyControlsToCurrent(); }
void MainWindow::onBlendModeChanged(int) {
  applyControlsToCurrent();
  updateBlendModeUi();
}
void MainWindow::onMbLowLodChanged(double) { applyControlsToCurrent(); }
void MainWindow::onMbHighSharpnessChanged(double) { applyControlsToCurrent(); }
void MainWindow::onPoissonMixChanged(double) { applyControlsToCurrent(); }
void MainWindow::onBlackLiftChanged(double) { applyControlsToCurrent(); }
void MainWindow::onChannelEnabledChanged(int) { applyControlsToCurrent(); }

// --- Watcher ---
void MainWindow::setupWatcher() {
  m_watcher = new QFileSystemWatcher(this);
  connect(m_watcher, &QFileSystemWatcher::fileChanged, this, &MainWindow::onWatcherFileChanged);
  connect(m_watcher, &QFileSystemWatcher::directoryChanged, this, &MainWindow::onWatcherFileChanged);

  m_watchDebounce = new QTimer(this);
  m_watchDebounce->setSingleShot(true);
  connect(m_watchDebounce, &QTimer::timeout, this, &MainWindow::onWatchTriggered);
}

void MainWindow::refreshWatcherPaths() {
  if (!m_watcher || !m_projectDir.has_value()) return;

  // Clear old
  const auto oldFiles = m_watcher->files();
  const auto oldDirs = m_watcher->directories();
  if (!oldFiles.isEmpty()) m_watcher->removePaths(oldFiles);
  if (!oldDirs.isEmpty()) m_watcher->removePaths(oldDirs);

  // Watch project dir + json + per-channel files
  const QString projDirQ = QString::fromStdString(m_projectDir->string());
  m_watcher->addPath(projDirQ);
  m_watcher->addPath(QString::fromStdString((cir::ProjectIO::ProjectJsonPath(*m_projectDir)).string()));

  for (const auto& ch : m_project.channels) {
    for (const auto* asset : {&ch.mesh.path, &ch.blend.path, &ch.black.mask_path,
                              &ch.photo.gain_path, &ch.blend.adaptive.map_path}) {
      if (!asset->empty()) {
        const auto path = *m_projectDir / *asset;
        m_watcher->addPath(QString::fromStdString(path.string()));
      }
    }
  }
}

void MainWindow::onWatcherFileChanged(const QString&) {
  if (!m_watchDebounce) return;
  m_watchDebounce->start(200); // debounce
}

void MainWindow::onWatchTriggered() {
  // Reload project when something changes
  onReloadProject();
}

} // namespace runtime_player
