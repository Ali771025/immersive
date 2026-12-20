#include "MainWindow.hpp"
#include "ProjectEditorWidget.hpp"
#include "MeshEditorWidget.hpp"
#include "MeshEditor3DWidget.hpp"
#include "BlendMaskToolWidget.hpp"
#include "BlendMultiProjectorWidget.hpp"
#include "AutoAssistWidget.hpp"
#include "RealtimeCalibWidget.hpp"
#include "StructuredLightWidget.hpp"
#include "AiAssistWidget.hpp"
#include "MeshPreviewController.hpp"
#include "MeshPreviewWindow.hpp"

#include <QGuiApplication>
#include <QMenuBar>
#include <QToolBar>
#include <QComboBox>
#include <QLabel>
#include <QFileDialog>
#include <QMessageBox>
#include <QStatusBar>
#include <QDir>
#include <QTabWidget>
#include <QProcess>
#include <QCoreApplication>
#include <QGridLayout>
#include <QSplitter>
#include <QVBoxLayout>
#include <QPalette>
#include <QColor>

#include <algorithm>
#include <cmath>

#include <cir/ProjectIO.hpp>
#include <cir/MeshGenerator.hpp>
#include <cir/MeshIO.hpp>

namespace calib_ui {

static std::filesystem::path toFs(const QString& s) {
  return std::filesystem::path(s.toStdString());
}

static std::optional<std::filesystem::path> resolveProjectDir(const std::filesystem::path& input) {
  if (input.empty()) return std::nullopt;
  std::error_code ec;
  std::filesystem::path p = input;

  if (std::filesystem::is_regular_file(p, ec) &&
      p.filename() == cir::ProjectIO::kProjectJsonName) {
    p = p.parent_path();
  }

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

static bool nearlyEqual(double a, double b, double eps = 1e-6) {
  return std::fabs(a - b) <= eps;
}

static bool surfaceEqual(const cir::Surface& a, const cir::Surface& b) {
  if (a.type != b.type) return false;
  if (!nearlyEqual(a.width_m, b.width_m)) return false;
  if (!nearlyEqual(a.height_m, b.height_m)) return false;
  if (!nearlyEqual(a.radius_m, b.radius_m)) return false;
  if (!nearlyEqual(a.arc_deg, b.arc_deg)) return false;
  if (a.curved_axis != b.curved_axis) return false;
  if (!nearlyEqual(a.azimuth_deg, b.azimuth_deg)) return false;
  if (!nearlyEqual(a.elevation_deg, b.elevation_deg)) return false;
  return true;
}

static bool contentEqual(const cir::ContentModel& a, const cir::ContentModel& b) {
  if (a.mapping != b.mapping) return false;
  if (!nearlyEqual(a.fov_x_deg, b.fov_x_deg)) return false;
  if (!nearlyEqual(a.fov_y_deg, b.fov_y_deg)) return false;
  return true;
}

static bool meshApproxEqual(const cir::Mesh& a, const cir::Mesh& b, float eps = 1e-5f) {
  if (a.grid_w != b.grid_w || a.grid_h != b.grid_h) return false;
  if (a.vertices.size() != b.vertices.size()) return false;
  for (size_t i = 0; i < a.vertices.size(); ++i) {
    const auto& va = a.vertices[i];
    const auto& vb = b.vertices[i];
    if (std::fabs(va.pos_x - vb.pos_x) > eps) return false;
    if (std::fabs(va.pos_y - vb.pos_y) > eps) return false;
    if (std::fabs(va.u - vb.u) > eps) return false;
    if (std::fabs(va.v - vb.v) > eps) return false;
  }
  return true;
}

static QString findRuntimePlayerExe() {
  // Best effort:
  // - If running from build/apps/calib_ui, runtime is ../runtime_player/runtime_player
  // - If installed side-by-side, maybe in same dir
  const QString appDir = QCoreApplication::applicationDirPath();

  const QString sameDir = appDir + "/runtime_player";
  if (QFileInfo::exists(sameDir)) return sameDir;

  const QString sibling = appDir + "/../runtime_player/runtime_player";
  if (QFileInfo::exists(sibling)) return sibling;

  const QString sibling2 = appDir + "/../runtime_player";
  if (QFileInfo::exists(sibling2)) return sibling2;

  return sameDir; // fallback (will fail with message)
}

MainWindow::MainWindow() {
  setObjectName("MainWindow");
  setAutoFillBackground(true);

  QPalette pal = palette();
  pal.setColor(QPalette::Window, QColor(245, 247, 251));
  pal.setColor(QPalette::WindowText, QColor(31, 42, 68));
  pal.setColor(QPalette::Base, QColor(255, 255, 255));
  pal.setColor(QPalette::AlternateBase, QColor(238, 241, 247));
  pal.setColor(QPalette::Text, QColor(31, 42, 68));
  pal.setColor(QPalette::Button, QColor(47, 90, 166));
  pal.setColor(QPalette::ButtonText, QColor(255, 255, 255));
  pal.setColor(QPalette::Highlight, QColor(58, 108, 194));
  pal.setColor(QPalette::HighlightedText, QColor(255, 255, 255));
  setPalette(pal);

  static const char* kMainStyle = R"(
QMainWindow {
  background: #f5f7fb;
}
QMenuBar {
  background: #eef1f7;
  padding: 4px;
}
QMenuBar::item {
  padding: 6px 10px;
  margin: 2px 3px;
  border-radius: 6px;
}
QMenuBar::item:selected {
  background: #dbe3f2;
}
QMenu {
  background: #ffffff;
  border: 1px solid #d3d9e6;
  padding: 4px;
}
QMenu::item {
  padding: 6px 14px;
  border-radius: 6px;
}
QMenu::item:selected {
  background: #e2e9f6;
}
QToolBar {
  background: #eef1f7;
  border-bottom: 1px solid #d3d9e6;
  spacing: 6px;
}
QToolBar QLabel {
  color: #3d4455;
  font-weight: 600;
}
QTabWidget::pane {
  border: 1px solid #d3d9e6;
  border-radius: 8px;
  top: -1px;
  background: #ffffff;
}
QTabBar::tab {
  background: #e7ecf6;
  color: #3b4355;
  padding: 8px 14px;
  margin-right: 4px;
  border-top-left-radius: 8px;
  border-top-right-radius: 8px;
}
QTabBar::tab:selected {
  background: #ffffff;
  color: #1f2a44;
  border: 1px solid #d3d9e6;
  border-bottom: none;
}
QTabBar::tab:hover {
  background: #dde4f2;
}
QPushButton, QToolButton {
  background: #2f5aa6;
  color: #ffffff;
  border: none;
  border-radius: 6px;
  padding: 6px 12px;
}
QPushButton:hover, QToolButton:hover {
  background: #3a6cc2;
}
QPushButton:disabled, QToolButton:disabled {
  background: #b8c2d8;
  color: #f5f7fb;
}
QComboBox, QLineEdit, QSpinBox, QDoubleSpinBox, QTextEdit, QPlainTextEdit {
  background: #ffffff;
  border: 1px solid #c9d1e4;
  border-radius: 6px;
  padding: 4px 8px;
  color: #1f2a44;
  font-size: 12px;
  min-height: 24px;
}
QComboBox::drop-down {
  border-left: 1px solid #c9d1e4;
}
QGroupBox {
  border: 2px solid #5a6478;
  border-radius: 8px;
  margin-top: 10px;
  font-size: 12px;
}
QGroupBox::title {
  subcontrol-origin: margin;
  subcontrol-position: top left;
  padding: 0 6px;
  color: #2a3447;
  font-weight: 600;
  font-size: 12px;
}
QLabel, QCheckBox {
  font-size: 12px;
}
QStatusBar {
  background: #eef1f7;
  color: #3d4455;
}
)";
  setStyleSheet(kMainStyle);

  // Channel toolbar (for multi-projector workflows)
  auto* tb = addToolBar("Channel");
  tb->setMovable(false);
  auto* channelWidget = new QWidget(this);
  auto* channelGrid = new QGridLayout(channelWidget);
  channelGrid->setContentsMargins(4, 2, 4, 2);
  channelGrid->setHorizontalSpacing(6);
  channelGrid->setVerticalSpacing(2);
  auto* channelLabel = new QLabel("Active channel:");
  channelLabel->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
  m_channelCombo = new QComboBox();
  m_channelCombo->setMinimumWidth(160);
  channelGrid->addWidget(channelLabel, 0, 0);
  channelGrid->addWidget(m_channelCombo, 0, 1);
  channelGrid->setColumnStretch(1, 1);
  channelWidget->setLayout(channelGrid);
  tb->addWidget(channelWidget);
// بعد از این خطوط:
// channelGrid->addWidget(channelLabel, 0, 0);
// channelGrid->addWidget(m_channelCombo, 0, 1);

// اضافه کنید:
auto* screenLabel = new QLabel("Screen:");
screenLabel->setAlignment(Qt::AlignVCenter | Qt::AlignRight);
m_screenCombo = new QComboBox();
m_screenCombo->setMinimumWidth(120);

channelGrid->addWidget(screenLabel, 0, 2);
channelGrid->addWidget(m_screenCombo, 0, 3);
channelGrid->setColumnStretch(3, 1);
// پر کردن لیست صفحه‌ها:
const auto screens = QGuiApplication::screens();
for (int i = 0; i < screens.size(); ++i) {
  m_screenCombo->addItem(QString("Screen %1").arg(i), i);
}
if (!screens.isEmpty()) m_screenCombo->setCurrentIndex(0);

  m_tabs = new QTabWidget(this);
  setCentralWidget(m_tabs);

  m_projectEditor = new ProjectEditorWidget(this);
  m_meshEditor = new MeshEditorWidget(this);
  m_meshEditor3D = new MeshEditor3DWidget(this);
  m_blendTool = new BlendMaskToolWidget(this);
  m_blendMulti = new BlendMultiProjectorWidget(this);
  m_autoAssist = new AutoAssistWidget(this);
  m_realtimeCalib = new RealtimeCalibWidget(this);
  m_structuredLight = new StructuredLightWidget(this);
  m_aiAssist = new AiAssistWidget(this);
  m_previewController = new MeshPreviewController(this);

  m_tabs->addTab(m_projectEditor, "Project");

  auto* meshEditorTab = new QWidget(this);
  auto* meshLayout = new QVBoxLayout(meshEditorTab);
  meshLayout->setContentsMargins(0, 0, 0, 0);
  meshLayout->setSpacing(0);
  auto* meshSplit = new QSplitter(Qt::Horizontal, meshEditorTab);
  meshSplit->setChildrenCollapsible(false);
  meshSplit->addWidget(m_meshEditor);
  meshSplit->addWidget(m_meshEditor3D);
  meshSplit->setStretchFactor(0, 1);
  meshSplit->setStretchFactor(1, 1);
  meshLayout->addWidget(meshSplit);
  m_tabs->addTab(meshEditorTab, "Mesh Editor");
  m_tabs->addTab(m_blendTool, "Blend Mask (Legacy)");
  m_tabs->addTab(m_blendMulti, "Multi-Projector Blend (Pro)");
  m_tabs->addTab(m_autoAssist, "Auto Assist");
  m_tabs->addTab(m_realtimeCalib, "Realtime Calib");
  m_tabs->addTab(m_structuredLight, "Structured Light");
  m_tabs->addTab(m_aiAssist, "AI Assist");

  createMenus();
  statusBar()->showMessage("Ready");

  // Default project in memory
  m_project.project_name = "untitled";
  m_project.created_utc = cir::NowUtcIso8601();
  m_project.modified_utc = m_project.created_utc;
  m_project.surface.type = cir::SurfaceType::Flat;

  cir::Channel ch;
  ch.id = "P0";
  ch.mesh.grid_w = 32;
  ch.mesh.grid_h = 18;
  ch.mesh.path = "channels/P0/warp_mesh.bin";
  ch.blend.path = "channels/P0/blend_mask.png";
  ch.blend.gamma = 1.0f;
  ch.blend.adaptive.enabled = false;
  ch.blend.adaptive.mode = "contrast";
  ch.blend.adaptive.map_path = "channels/P0/content_adaptive.png";
  ch.blend.adaptive.strength = 1.0f;
  ch.color.lut3d_path = "channels/P0/color_lut.cube";
  ch.color.lut3d_size = 33;
  ch.black.mask_path = "";
  ch.black.lift = 0.0f;
  ch.black.map_path = "channels/P0/black_level_map.png";
  ch.black.gamma = 1.0f;
  ch.black.rolloff = 0.0f;
  m_project.channels = { ch };

  m_projectEditor->setProject(m_project);
  m_blendMulti->setProject(m_project);
  m_autoAssist->setProject(m_project);
  m_realtimeCalib->setProject(m_project, m_meshes);
  m_structuredLight->setProject(m_project, m_meshes);

  // Populate channel combo
  m_channelCombo->clear();
  for (const auto& ch : m_project.channels) {
    m_channelCombo->addItem(QString::fromStdString(ch.id));
  }
  m_activeChannelIdx = 0;
  m_channelCombo->setCurrentIndex(0);

  connect(m_projectEditor, &ProjectEditorWidget::projectChanged, this, &MainWindow::onProjectChanged);
  connect(m_meshEditor, &MeshEditorWidget::meshChanged, this, &MainWindow::onMeshChanged);
  connect(m_meshEditor3D, &MeshEditor3DWidget::meshEdited, this, [this](const cir::Mesh& mesh) {
    m_meshEditor->setMesh(mesh);
    onMeshChanged();
  });
  connect(m_blendTool, &BlendMaskToolWidget::blendMaskChanged, this, &MainWindow::onBlendToolChanged);
connect(m_screenCombo,
        QOverload<int>::of(&QComboBox::currentIndexChanged),
        this,
        [this](int idx) {
          if (idx < 0 || m_activeChannelIdx >= m_project.channels.size()) return;
          
          // ذخیره screen index در channel فعلی
          m_project.channels[m_activeChannelIdx].output.screen_index = idx;
          setDirty(true);
          
          // TODO: اطلاع‌رسانی به ابزارهایی که نیاز دارند
        });

  connect(m_blendMulti, &BlendMultiProjectorWidget::projectDataChanged, this, [this]() {
    setDirty(true);
  });
  connect(m_blendMulti, &BlendMultiProjectorWidget::masksWrittenToDisk, this, [this]() {
    statusBar()->showMessage("Blend masks exported to project folder", 4000);
  });
  connect(m_blendMulti, &BlendMultiProjectorWidget::requestProjectSave, this, [this]() {
    if (!m_projectDir.has_value()) {
      onSaveAs();
      return;
    }
    if (saveToDir(*m_projectDir)) {
      statusBar()->showMessage("Project and masks saved", 5000);
    }
  });

  connect(m_autoAssist, &AutoAssistWidget::meshSuggested, this, [this](int channelIndex, const cir::Mesh& mesh) {
    if (channelIndex < 0 || channelIndex >= (int)m_meshes.size()) return;
    m_meshes[channelIndex] = mesh;
    if (channelIndex == m_activeChannelIdx) {
      m_meshEditor->setMesh(mesh);
      if (m_meshEditor3D) m_meshEditor3D->setMesh(mesh);
    }
    if (m_realtimeCalib) {
      m_realtimeCalib->setMeshes(m_meshes);
    }
    setDirty(true);
  });

  connect(m_realtimeCalib, &RealtimeCalibWidget::meshSuggested, this, [this](int channelIndex, const cir::Mesh& mesh) {
    if (channelIndex < 0 || channelIndex >= (int)m_meshes.size()) return;
    m_meshes[channelIndex] = mesh;
    if (channelIndex == m_activeChannelIdx) {
      m_meshEditor->setMesh(mesh);
      if (m_meshEditor3D) m_meshEditor3D->setMesh(mesh);
    }
    setDirty(true);
  });

  
  connect(m_structuredLight, &StructuredLightWidget::calibrationFinished, this,
          [this](const cir::Project& updated, const std::vector<cir::Mesh>& meshes) {
    m_project = updated;
    m_meshes = meshes;
    syncWidgetsFromProject();
    setDirty(true);
    statusBar()->showMessage("Structured light calibration finished.", 5000);
  });

  connect(m_aiAssist, &AiAssistWidget::projectUpdated, this,
          [this](const cir::Project& updated, const std::vector<cir::Mesh>& meshes) {
    m_project = updated;
    m_meshes = meshes;
    syncWidgetsFromProject();
    setDirty(true);
    statusBar()->showMessage("AI refinement finished.", 5000);
  });


  connect(m_channelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged), this, [this](int idx) {
    if (idx < 0) return;

    // Persist currently edited mesh
    if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size()) {
      m_meshes[m_activeChannelIdx] = m_meshEditor->mesh();
    }

    m_activeChannelIdx = idx;

    // Load selected mesh into editor
    if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size()) {
      m_meshEditor->setMesh(m_meshes[m_activeChannelIdx]);
      if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[m_activeChannelIdx]);
    }

    // Update per-channel blend UI (legacy tool uses active channel gamma)
    if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_project.channels.size()) {
      const auto& ch = m_project.channels[m_activeChannelIdx];
      m_blendTool->setSuggestedOutputSize(ch.output.width, ch.output.height);
      m_blendTool->setBlendGamma(ch.blend.gamma);
      m_meshEditor->setSurfaceInfo(m_project.surface, ch.output.width, ch.output.height);
      m_screenCombo->setCurrentIndex(ch.output.screen_index);
      if (m_meshEditor3D) m_meshEditor3D->setSurface(m_project.surface);
    }
    //m_previewController->setActiveChannel(idx);
    m_blendMulti->setActiveChannelIndex(idx);
    m_autoAssist->setActiveChannelIndex(idx);
    m_realtimeCalib->setActiveChannelIndex(idx);
  });
connect(m_meshEditor, &MeshEditorWidget::meshChanged,
        this, [this]() {
    m_meshes[m_activeChannelIdx] = m_meshEditor->mesh();
    
    // ✨ جدید: ارسال به preview
    m_previewController->updateChannelMesh(m_activeChannelIdx, m_meshes[m_activeChannelIdx]);
});
  // Initialize meshes from default generator (one per channel)
  m_meshes.resize(m_project.channels.size());
  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    m_meshes[i] = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[i]);
  }
  if (!m_meshes.empty()) {
    m_meshEditor->setMesh(m_meshes[0]);
    if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[0]);
  }

  // Initialize blend tool from active channel
  if (!m_project.channels.empty()) {
    m_blendTool->setSuggestedOutputSize(m_project.channels[0].output.width, m_project.channels[0].output.height);
    m_blendTool->setBlendGamma(m_project.channels[0].blend.gamma);
    m_meshEditor->setSurfaceInfo(m_project.surface,
                                 m_project.channels[0].output.width,
                                 m_project.channels[0].output.height);
    if (m_meshEditor3D) m_meshEditor3D->setSurface(m_project.surface);
  }

  updateWindowTitle();
}

void MainWindow::createMenus() {
  auto* fileMenu = menuBar()->addMenu("&File");

  QAction* aNew = fileMenu->addAction("&New Project...");
  QAction* aOpen = fileMenu->addAction("&Open Project...");
  fileMenu->addSeparator();
  QAction* aSave = fileMenu->addAction("&Save");
  QAction* aSaveAs = fileMenu->addAction("Save &As...");
  QAction* aExport = fileMenu->addAction("Export Runtime &Bundle...");
  fileMenu->addSeparator();
  QAction* aExit = fileMenu->addAction("E&xit");

  connect(aNew, &QAction::triggered, this, &MainWindow::onNewProject);
  connect(aOpen, &QAction::triggered, this, &MainWindow::onOpenProject);
  connect(aSave, &QAction::triggered, this, &MainWindow::onSave);
  connect(aSaveAs, &QAction::triggered, this, &MainWindow::onSaveAs);
  connect(aExport, &QAction::triggered, this, &MainWindow::onExportRuntimeBundle);
  connect(aExit, &QAction::triggered, this, &QWidget::close);

  auto* toolsMenu = menuBar()->addMenu("&Tools");
  QAction* aGenMesh = toolsMenu->addAction("&Generate Default Warp Mesh (rebuild)");
  QAction* aApply = toolsMenu->addAction("&Apply to Runtime (Launch & Watch)");
  QAction* aFinalize = toolsMenu->addAction("&Finalize && Run (Export Bundle + Launch)");

  connect(aGenMesh, &QAction::triggered, this, &MainWindow::onGenerateDefaultMesh);
  connect(aApply, &QAction::triggered, this, &MainWindow::onApplyToRuntime);
  connect(aFinalize, &QAction::triggered, this, &MainWindow::onFinalizeAndRun);
}

void MainWindow::updateWindowTitle() {
  QString name = QString::fromStdString(m_project.project_name);
  QString dir = m_projectDir.has_value() ? QString::fromStdString(m_projectDir->string()) : "(unsaved)";
  QString star = m_dirty ? "*" : "";
  setWindowTitle(QString("calibration_ir - calib_ui - %1%2 - %3").arg(name, star, dir));
}

void MainWindow::setDirty(bool dirty) {
  m_dirty = dirty;
  updateWindowTitle();
}

void MainWindow::onProjectChanged() {
  // Project tab changed; reflect into memory
  syncProjectFromWidgets();
  setDirty(true);
}
// When mesh changes live (connect to meshChangedLive signal):
void MainWindow::onMeshChangedLive() {
    if (m_activeChannelIdx >= 0 && m_activeChannelIdx < m_previewWindows.size()) {
        m_previewWindows[m_activeChannelIdx]->setMesh(m_meshes[m_activeChannelIdx]);
    }
}

// Initialize previews for each channel:
void MainWindow::openPreviews() {
    for (size_t i = 0; i < m_project.channels.size(); ++i) {
        int screenIdx = m_project.channels[i].output.screen_index;
        auto* preview = new MeshPreviewWindow(nullptr);
        preview->setTargetScreen(screenIdx);
        preview->setMesh(m_meshes[i]);
        preview->showFullScreen();
        m_previewWindows.push_back(preview);
    }
}

void MainWindow::onOpenLivePreviews() {
    m_previewController->openPreviewsForProject(m_project, m_meshes);
}
void MainWindow::onMeshChanged() {
  if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size()) {
    m_meshes[m_activeChannelIdx] = m_meshEditor->mesh();
  }
  if (m_meshEditor3D && m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size()) {
    m_meshEditor3D->setMesh(m_meshes[m_activeChannelIdx]);
  }
  if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_project.channels.size()) {
    auto& ch = m_project.channels[m_activeChannelIdx];
    if (ch.mesh.grid_w != m_meshes[m_activeChannelIdx].grid_w ||
        ch.mesh.grid_h != m_meshes[m_activeChannelIdx].grid_h) {
      ch.mesh.grid_w = m_meshes[m_activeChannelIdx].grid_w;
      ch.mesh.grid_h = m_meshes[m_activeChannelIdx].grid_h;
      if (m_projectEditor && m_activeChannelIdx == 0) {
        m_projectEditor->setProject(m_project);
      }
    }
  }
  if (m_realtimeCalib) {
    m_realtimeCalib->setMeshes(m_meshes);
  }
  setDirty(true);
}

void MainWindow::onBlendToolChanged() {
  // Update blend gamma in project (mask generation is saved on save)
  m_syncBlendGammaFromTool = true;
  syncProjectFromWidgets();
  m_syncBlendGammaFromTool = false;
  setDirty(true);
}

void MainWindow::syncProjectFromWidgets() {
  const auto prevProject = m_project;

  // Base project from editor
  m_project = m_projectEditor->project();

  // Ensure at least one channel
  if (m_project.channels.empty()) {
    cir::Channel ch;
    ch.id = "P0";
    ch.mesh.path = "channels/P0/warp_mesh.bin";
    ch.blend.path = "channels/P0/blend_mask.png";
    m_project.channels = { ch };
  }

  // Ensure mesh array matches channel count
  if ((int)m_meshes.size() != (int)m_project.channels.size()) {
    m_meshes.resize(m_project.channels.size());
    for (int i=0; i<(int)m_project.channels.size(); ++i) {
      if (!m_meshes[i].Valid()) {
        m_meshes[i] = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[i]);
      }
    }
    // keep active index valid
    if (m_activeChannelIdx >= (int)m_meshes.size()) m_activeChannelIdx = 0;
  }

  const bool surfaceChanged = !surfaceEqual(prevProject.surface, m_project.surface) ||
                              !contentEqual(prevProject.content, m_project.content);
  if (surfaceChanged) {
    const int n = std::min({(int)m_meshes.size(),
                            (int)prevProject.channels.size(),
                            (int)m_project.channels.size()});
    for (int i = 0; i < n; ++i) {
      if (!m_meshes[i].Valid()) {
        m_meshes[i] = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[i]);
        continue;
      }
      const auto oldDefault = cir::MeshGenerator::GenerateDefault(prevProject, prevProject.channels[i]);
      if (meshApproxEqual(m_meshes[i], oldDefault)) {
        m_meshes[i] = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[i]);
      }
    }
    if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size()) {
      m_meshEditor->setMesh(m_meshes[m_activeChannelIdx]);
      if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[m_activeChannelIdx]);
    }
  }

  if (m_meshEditor && m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_project.channels.size()) {
    const auto& ch = m_project.channels[m_activeChannelIdx];
    const auto& curMesh = m_meshEditor->mesh();
    if (ch.mesh.grid_w >= 2 && ch.mesh.grid_h >= 2 &&
        (!curMesh.Valid() || curMesh.grid_w != ch.mesh.grid_w || curMesh.grid_h != ch.mesh.grid_h)) {
      m_meshEditor->applyMeshResolution(ch.mesh.grid_w, ch.mesh.grid_h);
    }
  }

  // Persist mesh currently edited
  if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size()) {
    m_meshes[m_activeChannelIdx] = m_meshEditor->mesh();
  }

  // Apply legacy blend gamma (active channel) when the blend tool is the source of change.
  if (m_syncBlendGammaFromTool &&
      m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_project.channels.size()) {
    m_project.channels[m_activeChannelIdx].blend.gamma = m_blendTool->blendGamma();
  }

  // Apply multi-projector coverage/blend-gen settings
  if (m_blendMulti) {
    m_blendMulti->applyToProject(m_project);
    m_blendMulti->updateProjectMetadata(m_project);
  }
  if (m_autoAssist) {
    m_autoAssist->updateProjectMetadata(m_project);
  }
  if (m_realtimeCalib) {
    m_realtimeCalib->updateProjectMetadata(m_project, m_meshes);
  }

  // Keep legacy UI consistent
  if (!m_project.channels.empty()) {
    const auto& ch = m_project.channels[m_activeChannelIdx];
    m_blendTool->setSuggestedOutputSize(ch.output.width, ch.output.height);
    m_blendTool->setBlendGamma(ch.blend.gamma);
    if (m_meshEditor) {
      m_meshEditor->setSurfaceInfo(m_project.surface, ch.output.width, ch.output.height);
    }
    if (m_meshEditor3D) {
      m_meshEditor3D->setSurface(m_project.surface);
    }
  }
}

void MainWindow::syncWidgetsFromProject() {
  m_projectEditor->setProject(m_project);
  if (m_blendMulti) m_blendMulti->setProject(m_project);
  if (m_autoAssist) m_autoAssist->setProject(m_project);
  if (m_realtimeCalib) m_realtimeCalib->setProject(m_project, m_meshes);
  if (m_structuredLight) m_structuredLight->setProject(m_project, m_meshes);
  if (m_aiAssist) m_aiAssist->setProject(m_project, m_meshes);

  // Update channel combo items
  const int prevIdx = m_activeChannelIdx;
  m_channelCombo->blockSignals(true);
  m_channelCombo->clear();
  for (const auto& ch : m_project.channels) {
    m_channelCombo->addItem(QString::fromStdString(ch.id));
  }
  m_activeChannelIdx = std::min(prevIdx, (int)m_project.channels.size()-1);
  if (m_activeChannelIdx < 0) m_activeChannelIdx = 0;
  m_channelCombo->setCurrentIndex(m_activeChannelIdx);
  m_channelCombo->blockSignals(false);

  // Legacy blend tool
  if (!m_project.channels.empty()) {
    auto& ch = m_project.channels[m_activeChannelIdx];
    m_blendTool->setSuggestedOutputSize(ch.output.width, ch.output.height);
    m_blendTool->setBlendGamma(ch.blend.gamma);
  }

  // Mesh editor: show active channel mesh
  if (m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_meshes.size() && m_meshes[m_activeChannelIdx].Valid()) {
    m_meshEditor->setMesh(m_meshes[m_activeChannelIdx]);
    if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[m_activeChannelIdx]);
  }
  if (m_meshEditor && m_activeChannelIdx >= 0 && m_activeChannelIdx < (int)m_project.channels.size()) {
    const auto& ch = m_project.channels[m_activeChannelIdx];
    m_meshEditor->setSurfaceInfo(m_project.surface, ch.output.width, ch.output.height);
    if (m_meshEditor3D) m_meshEditor3D->setSurface(m_project.surface);
  }
}

bool MainWindow::maybeSave() {
  if (!m_dirty) return true;

  auto ret = QMessageBox::warning(
    this,
    "Unsaved Changes",
    "The project has unsaved changes.\nDo you want to save them?",
    QMessageBox::Save | QMessageBox::Discard | QMessageBox::Cancel
  );

  if (ret == QMessageBox::Save) {
    onSave();
    return !m_dirty;
  }
  if (ret == QMessageBox::Cancel) return false;
  return true;
}

void MainWindow::onNewProject() {
  if (!maybeSave()) return;

  QString dir = QFileDialog::getExistingDirectory(this, "Select New Project Folder");
  if (dir.isEmpty()) return;

  QString projectDirQ = dir;
  if (!projectDirQ.endsWith(".cir")) projectDirQ += "/MyProject.cir";
  QDir().mkpath(projectDirQ);

  m_project = m_projectEditor->project();
  if (m_project.project_name.empty()) m_project.project_name = "MyProject";
  m_project.created_utc = cir::NowUtcIso8601();
  m_project.modified_utc = m_project.created_utc;

  // Generate default meshes (all channels)
  m_meshes.clear();
  m_meshes.resize(m_project.channels.size());
  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    m_meshes[i] = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[i]);
  }
  m_activeChannelIdx = 0;
  if (!m_meshes.empty()) {
    m_meshEditor->setMesh(m_meshes[0]);
    if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[0]);
  }

  setCurrentProjectDir(toFs(projectDirQ));
  if (saveToDir(*m_projectDir)) {
    statusBar()->showMessage("Created new project: " + projectDirQ, 5000);
  }
}


void MainWindow::onOpenProject() {
  if (!maybeSave()) return;

  // Prefer direct selection of project.cir.json.
  const QString jsonPath = QFileDialog::getOpenFileName(
    this,
    "Open project.cir.json",
    QString(),
    "CIR Project JSON (project.cir.json);;JSON Files (*.json);;All Files (*)");

  if (!jsonPath.isEmpty()) {
    try {
      const auto resolved = resolveProjectDir(toFs(jsonPath));
      if (!resolved.has_value()) {
        throw std::runtime_error("Invalid project path. Select a .cir folder that contains project.cir.json.");
      }
      loadFromDir(*resolved);
      statusBar()->showMessage("Opened: " + QString::fromStdString(resolved->string()), 5000);
    } catch (const std::exception& e) {
      QMessageBox::critical(this, "Open failed", e.what());
    }
    return;
  }

  const QString dir = QFileDialog::getExistingDirectory(this, "Open Project Folder (.cir)");
  if (dir.isEmpty()) return;

  try {
    const auto resolved = resolveProjectDir(toFs(dir));
    if (!resolved.has_value()) {
      throw std::runtime_error("Invalid project path. Select a .cir folder that contains project.cir.json.");
    }
    loadFromDir(*resolved);
    statusBar()->showMessage("Opened: " + QString::fromStdString(resolved->string()), 5000);
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Open failed", e.what());
  }
}

void MainWindow::onSave() {
  if (!m_projectDir.has_value()) {
    onSaveAs();
    return;
  }
  if (saveToDir(*m_projectDir)) {
    statusBar()->showMessage("Saved", 3000);
  }
}

void MainWindow::onSaveAs() {
  QString dir = QFileDialog::getExistingDirectory(this, "Save Project As...");
  if (dir.isEmpty()) return;

  QString outDir = dir;
  if (!outDir.endsWith(".cir")) outDir += "/MyProject.cir";
  QDir().mkpath(outDir);

  setCurrentProjectDir(toFs(outDir));
  if (saveToDir(*m_projectDir)) {
    statusBar()->showMessage("Saved as: " + outDir, 5000);
  }
}

void MainWindow::onExportRuntimeBundle() {
  if (!m_projectDir.has_value()) {
    QMessageBox::information(this, "Export Bundle", "Save the project before exporting a bundle.");
    return;
  }

  syncProjectFromWidgets();

  const std::filesystem::path defaultDir = *m_projectDir / "bundle";
  QString outDir = QFileDialog::getExistingDirectory(
    this,
    "Export Runtime Bundle To...",
    QString::fromStdString(defaultDir.string())
  );
  if (outDir.isEmpty()) return;

  QDir().mkpath(outDir);
  const auto bundleDir = toFs(outDir);

  try {
    auto report = cir::ProjectIO::ExportRuntimeBundle(*m_projectDir, m_project, bundleDir);
    if (!report.missing_files.empty()) {
      QStringList missing;
      for (const auto& p : report.missing_files) {
        missing << QString::fromStdString(p.string());
        if (missing.size() >= 6) break;
      }
      QString msg = "Bundle exported with missing files:\n" + missing.join("\n");
      if ((int)report.missing_files.size() > missing.size()) {
        msg += QString("\n... and %1 more").arg(report.missing_files.size() - missing.size());
      }
      QMessageBox::warning(this, "Export Bundle", msg);
    } else {
      statusBar()->showMessage("Bundle exported to: " + outDir, 6000);
    }
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Export failed", e.what());
  }
}

bool MainWindow::saveToDir(const std::filesystem::path& dir) {
  try {
    syncProjectFromWidgets();
    m_project.modified_utc = cir::NowUtcIso8601();

    // Ensure default paths
    for (auto& ch : m_project.channels) {
      if (ch.mesh.path.empty()) ch.mesh.path = "channels/" + ch.id + "/warp_mesh.bin";
      if (ch.blend.path.empty()) ch.blend.path = "channels/" + ch.id + "/blend_mask.png";
      if (ch.black.mask_path.empty()) ch.black.mask_path = ""; // optional
    }

    // Save JSON
    cir::ProjectIO::SaveToDir(dir, m_project);

    // Save meshes (all channels)
    if ((int)m_meshes.size() != (int)m_project.channels.size()) {
      // Should not happen, but be safe
      m_meshes.resize(m_project.channels.size());
    }

    for (int i=0; i<(int)m_project.channels.size(); ++i) {
      const auto& ch = m_project.channels[i];
      std::filesystem::path meshPath = dir / ch.mesh.path;
      std::filesystem::create_directories(meshPath.parent_path());
      if (m_meshes[i].Valid()) {
        cir::MeshIO::Save(meshPath, m_meshes[i]);
      }
    }

    // Ensure blend masks exist.
    // - If user created a legacy mask in the active channel, write it.
    // - Otherwise, if file missing, write a full-white mask (no blending).
    for (int i=0; i<(int)m_project.channels.size(); ++i) {
      const auto& ch = m_project.channels[i];
      std::filesystem::path blendPath = dir / ch.blend.path;
      std::filesystem::create_directories(blendPath.parent_path());

      if (i == m_activeChannelIdx && !m_blendTool->currentMask().isNull()) {
        m_blendTool->currentMask().save(QString::fromStdString(blendPath.string()));
        continue;
      }

      if (!std::filesystem::exists(blendPath)) {
        QImage white(ch.output.width, ch.output.height, QImage::Format_Grayscale8);
        white.fill(255);
        white.save(QString::fromStdString(blendPath.string()));
      }
    }

    setDirty(false);
    return true;
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Save failed", e.what());
    return false;
  }
}


void MainWindow::loadFromDir(const std::filesystem::path& dir) {
  m_project = cir::ProjectIO::LoadFromDir(dir);
  setCurrentProjectDir(dir);

  // Load meshes (all channels)
  m_meshes.clear();
  m_meshes.resize(m_project.channels.size());

  for (int i=0; i<(int)m_project.channels.size(); ++i) {
    const auto& ch = m_project.channels[i];
    const auto meshPath = dir / ch.mesh.path;
    if (std::filesystem::exists(meshPath)) {
      m_meshes[i] = cir::MeshIO::Load(meshPath);
    } else {
      m_meshes[i] = cir::MeshGenerator::GenerateDefault(m_project, ch);
    }
  }

  // Load active channel resources into editors
  m_activeChannelIdx = 0;
  if (!m_meshes.empty() && m_meshes[0].Valid()) {
    m_meshEditor->setMesh(m_meshes[0]);
    if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[0]);
  }

  if (!m_project.channels.empty()) {
    const auto& ch0 = m_project.channels[0];

    // Load legacy blend mask preview (optional)
    const auto blendPath = dir / ch0.blend.path;
    if (std::filesystem::exists(blendPath)) {
      QImage mask(QString::fromStdString(blendPath.string()));
      if (!mask.isNull()) {
        m_blendTool->setCurrentMask(mask);
      }
    }
  }

  syncWidgetsFromProject();
  setDirty(false);
}


void MainWindow::setCurrentProjectDir(const std::filesystem::path& dir) {
  m_projectDir = dir;
  if (m_blendMulti) {
    m_blendMulti->setProjectDir(QString::fromStdString(dir.string()));
  }
  if (m_structuredLight) {
    m_structuredLight->setProjectDir(dir);
  }
  if (m_aiAssist) {
    m_aiAssist->setProjectDir(dir);
  }
  updateWindowTitle();
}


void MainWindow::onGenerateDefaultMesh() {
  syncProjectFromWidgets();
  if (m_project.channels.empty()) return;
  if (m_activeChannelIdx < 0 || m_activeChannelIdx >= (int)m_project.channels.size()) return;

  // Rebuild default mesh for active channel
  m_meshes[m_activeChannelIdx] = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[m_activeChannelIdx]);
  m_meshEditor->setMesh(m_meshes[m_activeChannelIdx]);
  if (m_meshEditor3D) m_meshEditor3D->setMesh(m_meshes[m_activeChannelIdx]);

  setDirty(true);
  statusBar()->showMessage("Default mesh regenerated (active channel). Save to write to disk.", 5000);
}


void MainWindow::onApplyToRuntime() {
  if (!m_projectDir.has_value()) {
    QMessageBox::information(this, "Info", "Please save the project first.");
    return;
  }
  if (m_dirty) {
    onSave();
    if (m_dirty) return; // save failed/cancelled
  }

  const QString exe = findRuntimePlayerExe();
  if (!QFileInfo::exists(exe)) {
    QMessageBox::critical(this, "Runtime not found",
                          "Could not find runtime_player executable.\n"
                          "Build it in the same build tree as calib_ui.\n"
                          "Expected near: " + exe);
    return;
  }

  QStringList args;
  args << "--project" << QString::fromStdString(m_projectDir->string()) << "--watch";

  bool ok = QProcess::startDetached(exe, args);
  if (!ok) {
    QMessageBox::critical(this, "Launch failed", "Failed to start runtime_player.");
    return;
  }
  statusBar()->showMessage("Launched runtime_player (watch mode).", 5000);
}

void MainWindow::onFinalizeAndRun() {
  if (!m_projectDir.has_value()) {
    QMessageBox::information(this, "Info", "Please save the project first.");
    return;
  }
  if (m_dirty) {
    onSave();
    if (m_dirty || !m_projectDir.has_value()) return;
  }

  syncProjectFromWidgets();

  const std::filesystem::path bundleDir = *m_projectDir / "bundle";
  QDir().mkpath(QString::fromStdString(bundleDir.string()));

  try {
    auto report = cir::ProjectIO::ExportRuntimeBundle(*m_projectDir, m_project, bundleDir);
    if (!report.missing_files.empty()) {
      QStringList missing;
      for (const auto& p : report.missing_files) {
        missing << QString::fromStdString(p.string());
        if (missing.size() >= 6) break;
      }
      QString msg = "Bundle exported with missing files:\n" + missing.join("\n");
      if ((int)report.missing_files.size() > missing.size()) {
        msg += QString("\n... and %1 more").arg(report.missing_files.size() - missing.size());
      }
      QMessageBox::warning(this, "Finalize", msg);
    } else {
      statusBar()->showMessage("Bundle exported to: " + QString::fromStdString(bundleDir.string()), 6000);
    }
  } catch (const std::exception& e) {
    QMessageBox::critical(this, "Finalize failed", e.what());
    return;
  }

  const QString exe = findRuntimePlayerExe();
  if (!QFileInfo::exists(exe)) {
    QMessageBox::critical(this, "Runtime not found",
                          "Could not find runtime_player executable.\n"
                          "Build it in the same build tree as calib_ui.\n"
                          "Expected near: " + exe);
    return;
  }

  QStringList args;
  args << "--project" << QString::fromStdString(bundleDir.string()) << "--watch";

  bool ok = QProcess::startDetached(exe, args);
  if (!ok) {
    QMessageBox::critical(this, "Launch failed", "Failed to start runtime_player.");
    return;
  }
  statusBar()->showMessage("Finalized bundle and launched runtime_player (watch mode).", 5000);
}

} // namespace calib_ui
