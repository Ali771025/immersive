#include "MeshEditorWidget.hpp"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QScrollArea>
#include <QSplitter>
#include <QSizePolicy>
#include <QFrame>
#include <QTabWidget>
#include <QPainter>
#include <QMouseEvent>
#include <QCheckBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QPushButton>
#include <QLabel>
#include <QPainterPath>
#include <QFileDialog>
#include <QComboBox>
#include <QFileInfo>
#include <QSignalBlocker>
#include <QTimer>
#include <algorithm>
#include <cmath>

namespace calib_ui {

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

MeshEditorWidget::MeshEditorWidget(QWidget* parent) : QWidget(parent) {
  auto* root = new QHBoxLayout(this);
  root->setContentsMargins(0, 0, 0, 0);
  root->setSpacing(0);

  auto* splitter = new QSplitter(Qt::Horizontal, this);
  splitter->setChildrenCollapsible(false);
  splitter->setHandleWidth(6);
  root->addWidget(splitter);

  auto* viewContainer = new QWidget();
  auto* viewLayout = new QVBoxLayout(viewContainer);
  viewLayout->setContentsMargins(12, 12, 12, 12);
  viewLayout->setSpacing(8);

  m_viewport = new QWidget(viewContainer);
  m_viewport->setSizePolicy(QSizePolicy::Expanding, QSizePolicy::Expanding);
  m_viewport->setAttribute(Qt::WA_TransparentForMouseEvents, true);
  m_viewport->setAttribute(Qt::WA_NoSystemBackground, true);
  m_viewport->setAutoFillBackground(false);
  viewLayout->addWidget(m_viewport, 1);

  m_info = new QLabel("Left drag: move vertex | Right click: pin/unpin | Use coarse mode for large adjustments, fine mode for local tweaks. Weight map scales smoothing.", viewContainer);
  m_info->setWordWrap(true);
  viewLayout->addWidget(m_info);

  splitter->addWidget(viewContainer);

  auto* dock = new QFrame();
  dock->setObjectName("meshEditorDock");
  dock->setFrameShape(QFrame::NoFrame);
  dock->setMinimumWidth(280);
  dock->setMaximumWidth(380);
  dock->setStyleSheet("QFrame#meshEditorDock { background: #eef1f7; border-left: 1px solid #d3d9e6; }");

  auto* dockLayout = new QVBoxLayout(dock);
  dockLayout->setContentsMargins(12, 12, 12, 12);
  dockLayout->setSpacing(10);

  auto* dockTitle = new QLabel("Mesh Controls", dock);
  dockTitle->setObjectName("meshEditorTitle");
  dockTitle->setStyleSheet("font-weight: 600; color: #2a3447;");
  dockLayout->addWidget(dockTitle);

  auto* dockTabs = new QTabWidget(dock);
  dockTabs->setObjectName("meshEditorTabs");
  dockTabs->setDocumentMode(true);
  dockTabs->setStyleSheet("QTabBar::tab { padding: 4px 8px; font-size: 11px; }");
  dockLayout->addWidget(dockTabs, 1);

  auto* editTab = new QWidget(dockTabs);
  auto* editTabLayout = new QVBoxLayout(editTab);
  editTabLayout->setContentsMargins(0, 0, 0, 0);
  editTabLayout->setSpacing(0);

  auto* editScroll = new QScrollArea(editTab);
  editScroll->setWidgetResizable(true);
  editScroll->setFrameShape(QFrame::NoFrame);
  editTabLayout->addWidget(editScroll);

  auto* editPanel = new QWidget(editScroll);
  editScroll->setWidget(editPanel);

  auto* editLayout = new QVBoxLayout(editPanel);
  editLayout->setContentsMargins(0, 0, 0, 0);
  editLayout->setSpacing(10);

  auto* constraintsBox = new QGroupBox("Constraints", editPanel);
  auto* constraintsLayout = new QGridLayout(constraintsBox);
  constraintsLayout->setContentsMargins(10, 8, 10, 8);
  constraintsLayout->setHorizontalSpacing(6);
  constraintsLayout->setVerticalSpacing(6);

  m_constrain = new QCheckBox("Constrain (avoid flips)", constraintsBox);
  m_constrain->setChecked(true);
  m_snap = new QCheckBox("Snap", constraintsBox);
  m_snap->setChecked(false);
  m_snapStep = makeDouble(0.001, 0.2, 0.005, 3);
  m_snapStep->setValue(0.02);
  m_lockEdges = new QCheckBox("Lock boundary edges", constraintsBox);
  m_lockEdges->setChecked(false);

  constraintsLayout->addWidget(m_constrain, 0, 0, 1, 3);
  constraintsLayout->addWidget(m_snap, 1, 0);
  constraintsLayout->addWidget(new QLabel("Step:", constraintsBox), 1, 1);
  constraintsLayout->addWidget(m_snapStep, 1, 2);
  constraintsLayout->addWidget(m_lockEdges, 2, 0, 1, 3);

  editLayout->addWidget(constraintsBox);

  auto* actionsBox = new QGroupBox("Actions", editPanel);
  auto* actionsLayout = new QGridLayout(actionsBox);
  actionsLayout->setContentsMargins(10, 8, 10, 8);
  actionsLayout->setHorizontalSpacing(6);
  actionsLayout->setVerticalSpacing(6);

  m_btnResetPos = new QPushButton("Reset POS", actionsBox);
  m_btnResetUV = new QPushButton("Reset UV", actionsBox);
  m_btnClearPins = new QPushButton("Clear Pins", actionsBox);
  m_btnDiagnostics = new QPushButton("Edit Diagnostics", actionsBox);

  actionsLayout->addWidget(m_btnResetPos, 0, 0);
  actionsLayout->addWidget(m_btnResetUV, 0, 1);
  actionsLayout->addWidget(m_btnClearPins, 1, 0, 1, 2);
  actionsLayout->addWidget(m_btnDiagnostics, 2, 0, 1, 2);
  actionsLayout->setColumnStretch(0, 1);
  actionsLayout->setColumnStretch(1, 1);

  editLayout->addWidget(actionsBox);
  m_diagInfo = new QLabel("Diagnostics: click a vertex, then press Edit Diagnostics.", editPanel);
  m_diagInfo->setWordWrap(true);
  m_diagInfo->setStyleSheet("color: #607089;");
  editLayout->addWidget(m_diagInfo);

  auto* coarseBox = new QGroupBox("Coarse Controls", editPanel);
  auto* coarseLayout = new QGridLayout(coarseBox);
  coarseLayout->setContentsMargins(10, 8, 10, 8);
  coarseLayout->setHorizontalSpacing(6);
  coarseLayout->setVerticalSpacing(6);

  m_editMode = new QComboBox(coarseBox);
  m_editMode->addItem("Fine (full mesh)");
  m_editMode->addItem("Coarse control (multi-res)");
  m_coarseW = makeInt(3, 16, 1);
  m_coarseW->setValue(6);
  m_coarseH = makeInt(3, 16, 1);
  m_coarseH->setValue(4);
  m_showCoarse = new QCheckBox("Show coarse overlay", coarseBox);
  m_showCoarse->setChecked(true);

  coarseLayout->addWidget(new QLabel("Edit mode:", coarseBox), 0, 0);
  coarseLayout->addWidget(m_editMode, 0, 1, 1, 3);
  coarseLayout->addWidget(new QLabel("Grid:", coarseBox), 1, 0);
  coarseLayout->addWidget(m_coarseW, 1, 1);
  coarseLayout->addWidget(new QLabel("x", coarseBox), 1, 2);
  coarseLayout->addWidget(m_coarseH, 1, 3);
  coarseLayout->addWidget(m_showCoarse, 2, 0, 1, 4);

  editLayout->addWidget(coarseBox);

  auto* scanBox = new QGroupBox("Scan Overlay", editPanel);
  auto* scanLayout = new QGridLayout(scanBox);
  scanLayout->setContentsMargins(10, 8, 10, 8);
  scanLayout->setHorizontalSpacing(6);
  scanLayout->setVerticalSpacing(6);

  m_scanOverlay = new QCheckBox("Enable scan overlay", scanBox);
  m_scanOverlay->setChecked(true);
  m_scanPattern = new QComboBox(scanBox);
  m_scanPattern->addItem("Vertical scan");
  m_scanPattern->addItem("Horizontal scan");
  m_scanPattern->addItem("Checker");
  m_scanPattern->addItem("Crosshatch");
  m_scanPattern->addItem("Sweep line");
  m_scanSweepAxis = new QComboBox(scanBox);
  m_scanSweepAxis->addItem("Vertical");
  m_scanSweepAxis->addItem("Horizontal");
  m_scanSpacing = makeInt(8, 256, 2);
  m_scanSpacing->setValue(44);
  m_scanSweepWidth = makeInt(2, 320, 2);
  m_scanSweepWidth->setValue(56);
  m_scanOpacity = makeDouble(0.0, 1.0, 0.05, 2);
  m_scanOpacity->setValue(0.28);
  m_scanAnimate = new QCheckBox("Animate", scanBox);
  m_scanAnimate->setChecked(true);
  m_scanSpeed = makeInt(1, 60, 1);
  m_scanSpeed->setValue(10);

  scanLayout->addWidget(m_scanOverlay, 0, 0, 1, 4);
  scanLayout->addWidget(new QLabel("Pattern:", scanBox), 1, 0);
  scanLayout->addWidget(m_scanPattern, 1, 1, 1, 3);
  scanLayout->addWidget(new QLabel("Spacing:", scanBox), 2, 0);
  scanLayout->addWidget(m_scanSpacing, 2, 1);
  scanLayout->addWidget(new QLabel("Sweep axis:", scanBox), 3, 0);
  scanLayout->addWidget(m_scanSweepAxis, 3, 1);
  scanLayout->addWidget(new QLabel("Sweep width:", scanBox), 3, 2);
  scanLayout->addWidget(m_scanSweepWidth, 3, 3);
  scanLayout->addWidget(new QLabel("Opacity:", scanBox), 2, 2);
  scanLayout->addWidget(m_scanOpacity, 2, 3);
  scanLayout->addWidget(m_scanAnimate, 4, 0, 1, 2);
  scanLayout->addWidget(new QLabel("Speed:", scanBox), 4, 2);
  scanLayout->addWidget(m_scanSpeed, 4, 3);

  editLayout->addWidget(scanBox);
  editLayout->addStretch(1);

  auto* smoothTab = new QWidget(dockTabs);
  auto* smoothTabLayout = new QVBoxLayout(smoothTab);
  smoothTabLayout->setContentsMargins(0, 0, 0, 0);
  smoothTabLayout->setSpacing(0);

  auto* smoothScroll = new QScrollArea(smoothTab);
  smoothScroll->setWidgetResizable(true);
  smoothScroll->setFrameShape(QFrame::NoFrame);
  smoothTabLayout->addWidget(smoothScroll);

  auto* smoothPanel = new QWidget(smoothScroll);
  smoothScroll->setWidget(smoothPanel);

  auto* smoothLayout = new QVBoxLayout(smoothPanel);
  smoothLayout->setContentsMargins(0, 0, 0, 0);
  smoothLayout->setSpacing(10);

  auto* smoothBox = new QGroupBox("Smoothing", smoothPanel);
  auto* smoothGrid = new QGridLayout(smoothBox);
  smoothGrid->setContentsMargins(10, 8, 10, 8);
  smoothGrid->setHorizontalSpacing(6);
  smoothGrid->setVerticalSpacing(6);

  m_smoothIters = makeInt(1, 50, 1);
  m_smoothIters->setValue(10);
  m_smoothLambda = makeDouble(0.0, 1.0, 0.05, 2);
  m_smoothLambda->setValue(0.35);
  m_btnSmooth = new QPushButton("Laplacian Smooth", smoothBox);
  m_preserveBoundary = new QCheckBox("Preserve boundary", smoothBox);
  m_preserveBoundary->setChecked(true);

  smoothGrid->addWidget(new QLabel("Iterations:", smoothBox), 0, 0);
  smoothGrid->addWidget(m_smoothIters, 0, 1);
  smoothGrid->addWidget(new QLabel("Lambda:", smoothBox), 0, 2);
  smoothGrid->addWidget(m_smoothLambda, 0, 3);
  smoothGrid->addWidget(m_preserveBoundary, 1, 0, 1, 2);
  smoothGrid->addWidget(m_btnSmooth, 1, 2, 1, 2);

  m_btnLoadWeights = new QPushButton("Load Weight Map...", smoothBox);
  m_btnClearWeights = new QPushButton("Clear Weight Map", smoothBox);
  m_weightInfo = new QLabel("Weight map: none", smoothBox);
  m_weightInfo->setWordWrap(true);
  m_weightInfo->setStyleSheet("color: #607089;");

  smoothGrid->addWidget(m_btnLoadWeights, 2, 0, 1, 2);
  smoothGrid->addWidget(m_btnClearWeights, 2, 2, 1, 2);
  smoothGrid->addWidget(m_weightInfo, 3, 0, 1, 4);
  smoothGrid->setColumnStretch(1, 1);
  smoothGrid->setColumnStretch(3, 1);

  smoothLayout->addWidget(smoothBox);
  smoothLayout->addStretch(1);

  auto* surfaceTab = new QWidget(dockTabs);
  auto* surfaceTabLayout = new QVBoxLayout(surfaceTab);
  surfaceTabLayout->setContentsMargins(0, 0, 0, 0);
  surfaceTabLayout->setSpacing(0);

  auto* surfaceScroll = new QScrollArea(surfaceTab);
  surfaceScroll->setWidgetResizable(true);
  surfaceScroll->setFrameShape(QFrame::NoFrame);
  surfaceTabLayout->addWidget(surfaceScroll);

  auto* surfacePanel = new QWidget(surfaceScroll);
  surfaceScroll->setWidget(surfacePanel);

  auto* surfaceLayout = new QVBoxLayout(surfacePanel);
  surfaceLayout->setContentsMargins(0, 0, 0, 0);
  surfaceLayout->setSpacing(10);

  auto* surfaceBox = new QGroupBox("Surface & Mesh Resolution", surfacePanel);
  auto* surfaceGrid = new QGridLayout(surfaceBox);
  surfaceGrid->setContentsMargins(10, 8, 10, 8);
  surfaceGrid->setHorizontalSpacing(6);
  surfaceGrid->setVerticalSpacing(6);

  m_surfaceTypeLabel = new QLabel("Type: flat", surfaceBox);
  m_surfaceSuggestLabel = new QLabel("Suggested grid: -- x --", surfaceBox);
  m_surfaceSuggestLabel->setStyleSheet("color: #607089;");

  m_meshResW = makeInt(4, 128, 1);
  m_meshResH = makeInt(4, 128, 1);
  m_meshResW->setValue(32);
  m_meshResH->setValue(18);
  m_meshResApply = new QPushButton("Apply Resolution", surfaceBox);
  m_meshResSuggested = new QPushButton("Use Suggested", surfaceBox);

  surfaceGrid->addWidget(m_surfaceTypeLabel, 0, 0, 1, 4);
  surfaceGrid->addWidget(m_surfaceSuggestLabel, 1, 0, 1, 4);
  surfaceGrid->addWidget(new QLabel("Grid W:", surfaceBox), 2, 0);
  surfaceGrid->addWidget(m_meshResW, 2, 1);
  surfaceGrid->addWidget(new QLabel("Grid H:", surfaceBox), 2, 2);
  surfaceGrid->addWidget(m_meshResH, 2, 3);
  surfaceGrid->addWidget(m_meshResSuggested, 3, 0, 1, 2);
  surfaceGrid->addWidget(m_meshResApply, 3, 2, 1, 2);

  surfaceLayout->addWidget(surfaceBox);
  surfaceLayout->addStretch(1);

  dockTabs->addTab(editTab, "Edit");
  dockTabs->addTab(smoothTab, "Smoothing");
  dockTabs->addTab(surfaceTab, "Surface");

  splitter->addWidget(dock);
  splitter->setStretchFactor(0, 1);
  splitter->setStretchFactor(1, 0);

  connect(m_btnResetPos, &QPushButton::clicked, this, &MeshEditorWidget::onResetPos);
  connect(m_btnResetUV, &QPushButton::clicked, this, &MeshEditorWidget::onResetUV);
  connect(m_btnSmooth, &QPushButton::clicked, this, &MeshEditorWidget::onSmooth);
  connect(m_btnLoadWeights, &QPushButton::clicked, this, &MeshEditorWidget::onLoadWeightMap);
  connect(m_btnClearWeights, &QPushButton::clicked, this, &MeshEditorWidget::onClearWeightMap);
  connect(m_btnClearPins, &QPushButton::clicked, this, &MeshEditorWidget::onClearPins);
  connect(m_btnDiagnostics, &QPushButton::clicked, this, &MeshEditorWidget::onShowDiagnostics);
  connect(m_lockEdges, &QCheckBox::stateChanged, this, &MeshEditorWidget::onToggleLockEdges);
  connect(m_editMode, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MeshEditorWidget::onToggleEditMode);
  connect(m_coarseW, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onCoarseGridChanged);
  connect(m_coarseH, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onCoarseGridChanged);
  connect(m_meshResApply, &QPushButton::clicked, this, &MeshEditorWidget::onApplyMeshResolution);
  connect(m_meshResSuggested, &QPushButton::clicked, this, &MeshEditorWidget::onUseSuggestedResolution);
  connect(m_meshResW, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onMeshResolutionEdited);
  connect(m_meshResH, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onMeshResolutionEdited);
  connect(m_scanOverlay, &QCheckBox::stateChanged, this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanPattern, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanSweepAxis, QOverload<int>::of(&QComboBox::currentIndexChanged), this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanSpacing, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanSweepWidth, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanOpacity, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanAnimate, &QCheckBox::stateChanged, this, &MeshEditorWidget::onScanOverlayChanged);
  connect(m_scanSpeed, QOverload<int>::of(&QSpinBox::valueChanged), this, &MeshEditorWidget::onScanOverlayChanged);

  m_scanTimer = new QTimer(this);
  m_scanTimer->setInterval(33);
  connect(m_scanTimer, &QTimer::timeout, this, [this]() {
    const int speed = m_scanSpeed ? std::max(1, m_scanSpeed->value()) : 10;
    m_scanPhase = (m_scanPhase + speed) % 10000;
    update();
  });

  setMouseTracking(true);
  setMinimumHeight(420);
  onScanOverlayChanged();
}

void MeshEditorWidget::setMesh(const cir::Mesh& mesh) {
  m_mesh = mesh;
  if (!m_mesh.Valid()) {
    // Create a small default
    m_mesh.grid_w = 8;
    m_mesh.grid_h = 5;
    m_mesh.vertices.resize((size_t)m_mesh.grid_w * (size_t)m_mesh.grid_h);
    rebuildDefaults();
    m_mesh = m_defaultMesh;
  } else {
    // Build default mesh for reset buttons
    rebuildDefaults();
  }
  ensurePinStorage();
  applyEdgePinning();
  rebuildCoarseState();
  refreshResiduals();
  if (m_meshResW && m_meshResH && m_mesh.Valid()) {
    QSignalBlocker b1(m_meshResW);
    QSignalBlocker b2(m_meshResH);
    m_meshResW->setValue(m_mesh.grid_w);
    m_meshResH->setValue(m_mesh.grid_h);
    m_meshResUserEdited = false;
  }
  updateSurfaceUi();
  setDiagnosticText("Diagnostics: click a vertex, then press Edit Diagnostics.");
  update();
}

void MeshEditorWidget::setSurfaceInfo(const cir::Surface& surface, int outputW, int outputH) {
  m_surfaceType = surface.type;
  m_outputW = outputW;
  m_outputH = outputH;
  updateSurfaceUi();
}

void MeshEditorWidget::applyMeshResolution(int newW, int newH) {
  if (newW < 2 || newH < 2) return;

  if (!m_mesh.Valid()) {
    m_mesh.grid_w = newW;
    m_mesh.grid_h = newH;
    m_mesh.vertices.resize((size_t)newW * (size_t)newH);
    for (int y = 0; y < newH; ++y) {
      for (int x = 0; x < newW; ++x) {
        float s = (float)x / (float)(newW - 1);
        float t = (float)y / (float)(newH - 1);
        cir::MeshVertex v{};
        v.pos_x = 2.0f * s - 1.0f;
        v.pos_y = 1.0f - 2.0f * t;
        v.u = s;
        v.v = t;
        m_mesh.vertices[(size_t)y * newW + x] = v;
      }
    }
  } else {
    if (newW == m_mesh.grid_w && newH == m_mesh.grid_h) return;

    cir::Mesh newMesh{};
    newMesh.grid_w = newW;
    newMesh.grid_h = newH;
    newMesh.vertices.resize((size_t)newW * (size_t)newH);

    for (int y = 0; y < newH; ++y) {
      for (int x = 0; x < newW; ++x) {
        float s = (float)x / (float)(newW - 1);
        float t = (float)y / (float)(newH - 1);
        QPointF p = samplePosFromMesh(m_mesh, s, t);
        cir::MeshVertex v{};
        v.pos_x = (float)p.x();
        v.pos_y = (float)p.y();
        v.u = s;
        v.v = t;
        newMesh.vertices[(size_t)y * newW + x] = v;
      }
    }

    m_mesh = newMesh;
  }

  if (m_meshResW && m_meshResH) {
    QSignalBlocker b1(m_meshResW);
    QSignalBlocker b2(m_meshResH);
    m_meshResW->setValue(newW);
    m_meshResH->setValue(newH);
  }
  m_meshResUserEdited = true;

  rebuildDefaults();
  ensurePinStorage();
  applyEdgePinning();
  rebuildCoarseState();
  refreshResiduals();
  emit meshChanged();
  update();
}

void MeshEditorWidget::rebuildDefaults() {
  m_defaultMesh.grid_w = m_mesh.grid_w;
  m_defaultMesh.grid_h = m_mesh.grid_h;
  m_defaultMesh.vertices.resize((size_t)m_defaultMesh.grid_w * (size_t)m_defaultMesh.grid_h);

  for (int y=0; y<m_defaultMesh.grid_h; ++y) {
    for (int x=0; x<m_defaultMesh.grid_w; ++x) {
      float s = (float)x / (float)(m_defaultMesh.grid_w - 1);
      float t = (float)y / (float)(m_defaultMesh.grid_h - 1);
      cir::MeshVertex v{};
      v.pos_x = 2.0f*s - 1.0f;
      v.pos_y = 1.0f - 2.0f*t;
      v.u = s;
      v.v = t;
      m_defaultMesh.vertices[(size_t)y*m_defaultMesh.grid_w + x] = v;
    }
  }
}

QRectF MeshEditorWidget::viewportRect() const {
  if (!m_viewport) {
    return QRectF(0, 0, width(), height());
  }
  QRect r = m_viewport->rect();
  if (r.width() <= 1 || r.height() <= 1) {
    return QRectF(0, 0, width(), height());
  }
  QPoint topLeft = m_viewport->mapTo(this, QPoint(0, 0));
  return QRectF(topLeft, r.size());
}

QSize MeshEditorWidget::suggestedMeshResolution() const {
  const float aspect = (m_outputH > 0) ? (float)m_outputW / (float)m_outputH : (16.0f / 9.0f);
  float baseH = 18.0f;
  float baseW = baseH * aspect;

  switch (m_surfaceType) {
    case cir::SurfaceType::Cylinder:
      baseW *= 1.4f;
      break;
    case cir::SurfaceType::Spherical:
    case cir::SurfaceType::Dome:
      baseW *= 1.2f;
      baseH *= 1.2f;
      break;
    case cir::SurfaceType::Flat:
    default:
      break;
  }

  int w = std::clamp((int)std::round(baseW), 4, 128);
  int h = std::clamp((int)std::round(baseH), 4, 128);
  return QSize(w, h);
}

void MeshEditorWidget::updateSurfaceUi() {
  if (m_surfaceTypeLabel) {
    QString typeLabel = "flat";
    switch (m_surfaceType) {
      case cir::SurfaceType::Cylinder: typeLabel = "cylinder"; break;
      case cir::SurfaceType::Spherical: typeLabel = "spherical"; break;
      case cir::SurfaceType::Dome: typeLabel = "dome"; break;
      case cir::SurfaceType::Flat:
      default: typeLabel = "flat"; break;
    }
    m_surfaceTypeLabel->setText(QString("Type: %1").arg(typeLabel));
  }

  QSize suggested = suggestedMeshResolution();
  if (m_surfaceSuggestLabel) {
    m_surfaceSuggestLabel->setText(QString("Suggested grid: %1 x %2").arg(suggested.width()).arg(suggested.height()));
  }

  if (!m_meshResUserEdited && m_meshResW && m_meshResH &&
      m_meshResW->value() == m_lastSuggestedW && m_meshResH->value() == m_lastSuggestedH) {
    QSignalBlocker b1(m_meshResW);
    QSignalBlocker b2(m_meshResH);
    m_meshResW->setValue(suggested.width());
    m_meshResH->setValue(suggested.height());
  }

  m_lastSuggestedW = suggested.width();
  m_lastSuggestedH = suggested.height();
}

QPointF MeshEditorWidget::posToPixel(float ndcX, float ndcY) const {
  // Map NDC to widget pixels. NDC y=+1 top, -1 bottom.
  QRectF view = viewportRect();
  if (view.width() <= 1.0 || view.height() <= 1.0) {
    return QPointF(0.0, 0.0);
  }
  double x = view.left() + (ndcX * 0.5 + 0.5) * view.width();
  double y = view.top() + (1.0 - (ndcY * 0.5 + 0.5)) * view.height();
  return QPointF(x, y);
}

void MeshEditorWidget::pixelToPos(const QPointF& px, float& outX, float& outY) const {
  QRectF view = viewportRect();
  if (view.width() <= 1.0 || view.height() <= 1.0) {
    outX = 0.0f;
    outY = 0.0f;
    return;
  }
  double x = std::clamp((px.x() - view.left()) / view.width(), 0.0, 1.0);
  double y = std::clamp((px.y() - view.top()) / view.height(), 0.0, 1.0);
  outX = (float)(x * 2.0 - 1.0);
  // invert because px y grows down, NDC y grows up:
  outY = (float)((1.0 - y) * 2.0 - 1.0);
}

bool MeshEditorWidget::isBoundary(const cir::Mesh& mesh, int vx, int vy) const {
  return (vx == 0 || vy == 0 || vx == mesh.grid_w - 1 || vy == mesh.grid_h - 1);
}

void MeshEditorWidget::ensurePinStorage() {
  const size_t n = m_mesh.Valid() ? m_mesh.vertices.size() : 0;
  if (m_pinned.size() != n) m_pinned.assign(n, false);
  if (m_autoEdgePins.size() != n) m_autoEdgePins.assign(n, false);
}

void MeshEditorWidget::applyEdgePinning() {
  if (!m_mesh.Valid()) return;
  if (m_pinned.size() != m_mesh.vertices.size()) ensurePinStorage();
  if (m_pinned.size() != m_mesh.vertices.size()) return;
  const bool lock = m_lockEdges ? m_lockEdges->isChecked() : false;
  const int W = m_mesh.grid_w;
  const int H = m_mesh.grid_h;
  for (int y=0; y<H; ++y) {
    for (int x=0; x<W; ++x) {
      const int idx = y*W + x;
      if (!lock && m_autoEdgePins[idx]) {
        m_pinned[idx] = false;
        m_autoEdgePins[idx] = false;
        continue;
      }
      if (lock && isBoundary(m_mesh, x, y)) {
        m_pinned[idx] = true;
        m_autoEdgePins[idx] = true;
      }
    }
  }
}

bool MeshEditorWidget::editingCoarse() const {
  return m_editMode && m_editMode->currentIndex() == 1 && m_coarseMesh.Valid();
}

QString MeshEditorWidget::diagnosticForVertex(const cir::Mesh& mesh, int idx, bool coarse) const {
  if (!mesh.Valid()) return "Diagnostics: no mesh loaded.";
  if (idx < 0 || idx >= (int)mesh.vertices.size()) {
    return "Diagnostics: no vertex selected. Left-click a point first.";
  }

  const int vx = idx % mesh.grid_w;
  const int vy = idx / mesh.grid_w;
  QString text = QString("Diagnostics for vertex (%1, %2) [%3]\n")
                   .arg(vx).arg(vy).arg(coarse ? "coarse" : "fine");

  bool blocked = false;
  if (!coarse) {
    const bool edgeLocked = m_lockEdges && m_lockEdges->isChecked() && isBoundary(mesh, vx, vy);
    const bool pinned = (idx >= 0 && idx < (int)m_pinned.size() && m_pinned[(size_t)idx]);

    if (edgeLocked) {
      text += "- Blocked: edge is locked by 'Lock boundary edges'.\n";
      blocked = true;
    }
    if (pinned) {
      text += "- Blocked: vertex is pinned.\n";
      blocked = true;
    }
  }

  if (m_constrain && m_constrain->isChecked()) {
    const int W = mesh.grid_w;
    const int H = mesh.grid_h;
    const float eps = 0.0005f;
    float minX = -1.0f;
    float maxX = 1.0f;
    float minY = -1.0f;
    float maxY = 1.0f;

    if (vx > 0) {
      const float left = mesh.vertices[(size_t)vy * W + (vx - 1)].pos_x + eps;
      minX = std::max(minX, left);
    }
    if (vx < W - 1) {
      const float right = mesh.vertices[(size_t)vy * W + (vx + 1)].pos_x - eps;
      maxX = std::min(maxX, right);
    }
    if (vy > 0) {
      const float up = mesh.vertices[(size_t)(vy - 1) * W + vx].pos_y - eps;
      maxY = std::min(maxY, up);
    }
    if (vy < H - 1) {
      const float down = mesh.vertices[(size_t)(vy + 1) * W + vx].pos_y + eps;
      minY = std::max(minY, down);
    }

    const float spanX = maxX - minX;
    const float spanY = maxY - minY;
    text += QString("- Constraint window: x[%1 .. %2], y[%3 .. %4]\n")
              .arg(minX, 0, 'f', 3).arg(maxX, 0, 'f', 3)
              .arg(minY, 0, 'f', 3).arg(maxY, 0, 'f', 3);

    if (spanX <= 0.0f || spanY <= 0.0f) {
      text += "- Blocked: local mesh ordering is collapsed (neighbors leave no legal movement).\n";
      blocked = true;
    } else if (spanX < 0.01f || spanY < 0.01f) {
      text += "- Limited: movement is very tight due to constraints.\n";
    }
  } else {
    text += "- Constrain is OFF.\n";
  }

  if (!blocked) {
    text += "- Movable: yes.";
  } else {
    text += "- Hint: unpin (right-click), clear pins, or unlock boundary edges.";
  }
  return text;
}

void MeshEditorWidget::setDiagnosticText(const QString& text) {
  if (m_diagInfo) m_diagInfo->setText(text);
}

QPointF MeshEditorWidget::samplePosFromMesh(const cir::Mesh& mesh, float u, float v) const {
  if (!mesh.Valid()) return QPointF(0, 0);
  const float fx = u * (float)(mesh.grid_w - 1);
  const float fy = v * (float)(mesh.grid_h - 1);
  const int x0 = std::clamp((int)std::floor(fx), 0, mesh.grid_w - 1);
  const int y0 = std::clamp((int)std::floor(fy), 0, mesh.grid_h - 1);
  const int x1 = std::min(x0 + 1, mesh.grid_w - 1);
  const int y1 = std::min(y0 + 1, mesh.grid_h - 1);

  const float tx = fx - (float)x0;
  const float ty = fy - (float)y0;

  const auto& v00 = mesh.vertices[(size_t)y0*mesh.grid_w + x0];
  const auto& v10 = mesh.vertices[(size_t)y0*mesh.grid_w + x1];
  const auto& v01 = mesh.vertices[(size_t)y1*mesh.grid_w + x0];
  const auto& v11 = mesh.vertices[(size_t)y1*mesh.grid_w + x1];

  auto lerp = [](float a, float b, float t) { return a + (b - a) * t; };
  const float ax0 = lerp(v00.pos_x, v10.pos_x, tx);
  const float ay0 = lerp(v00.pos_y, v10.pos_y, tx);
  const float ax1 = lerp(v01.pos_x, v11.pos_x, tx);
  const float ay1 = lerp(v01.pos_y, v11.pos_y, tx);

  return QPointF(lerp(ax0, ax1, ty), lerp(ay0, ay1, ty));
}

float MeshEditorWidget::weightForVertex(const cir::MeshVertex& v) const {
  if (!m_hasWeightMap || m_weightMap.isNull()) return 1.0f;
  const int px = std::clamp((int)std::round(v.u * (float)(m_weightMap.width() - 1)), 0, m_weightMap.width() - 1);
  const int py = std::clamp((int)std::round(v.v * (float)(m_weightMap.height() - 1)), 0, m_weightMap.height() - 1);
  const uchar* line = m_weightMap.constScanLine(py);
  const float w = line[px] / 255.0f;
  return std::clamp(w, 0.0f, 1.0f);
}

void MeshEditorWidget::rebuildCoarseState() {
  if (!m_mesh.Valid()) {
    m_coarseMesh = {};
    m_fineResiduals.clear();
    return;
  }

  const int cw = m_coarseW ? m_coarseW->value() : 0;
  const int ch = m_coarseH ? m_coarseH->value() : 0;
  if (cw < 2 || ch < 2) return;

  m_coarseMesh.grid_w = cw;
  m_coarseMesh.grid_h = ch;
  m_coarseMesh.vertices.resize((size_t)cw * (size_t)ch);

  for (int y=0; y<ch; ++y) {
    for (int x=0; x<cw; ++x) {
      float s = (float)x / (float)(cw - 1);
      float t = (float)y / (float)(ch - 1);
      QPointF p = samplePosFromMesh(m_mesh, s, t);
      cir::MeshVertex v{};
      v.pos_x = (float)p.x();
      v.pos_y = (float)p.y();
      v.u = s;
      v.v = t;
      m_coarseMesh.vertices[(size_t)y*cw + x] = v;
    }
  }

  refreshResiduals();
}

void MeshEditorWidget::applyCoarseDeformation() {
  if (!m_coarseMesh.Valid() || !m_mesh.Valid()) return;
  if (m_fineResiduals.size() != m_mesh.vertices.size()) refreshResiduals();

  for (int y=0; y<m_mesh.grid_h; ++y) {
    for (int x=0; x<m_mesh.grid_w; ++x) {
      const int idx = y*m_mesh.grid_w + x;
      if (isPinned(idx, x, y)) continue;

      const auto& fv = m_mesh.vertices[(size_t)idx];
      QPointF base = samplePosFromMesh(m_coarseMesh, fv.u, fv.v);
      QPointF res(0, 0);
      if ((size_t)idx < m_fineResiduals.size()) res = m_fineResiduals[(size_t)idx];
      m_mesh.vertices[(size_t)idx].pos_x = (float)(base.x() + res.x());
      m_mesh.vertices[(size_t)idx].pos_y = (float)(base.y() + res.y());
    }
  }
  emit meshChanged();
  update();
}

void MeshEditorWidget::refreshResiduals() {
  if (!m_mesh.Valid()) return;
  m_fineResiduals.resize(m_mesh.vertices.size(), QPointF(0, 0));
  if (!m_coarseMesh.Valid()) {
    std::fill(m_fineResiduals.begin(), m_fineResiduals.end(), QPointF(0, 0));
    return;
  }

  for (int y=0; y<m_mesh.grid_h; ++y) {
    for (int x=0; x<m_mesh.grid_w; ++x) {
      refreshResidualForVertex(y*m_mesh.grid_w + x);
    }
  }
}

void MeshEditorWidget::refreshResidualForVertex(int idx) {
  if (!m_coarseMesh.Valid() || !m_mesh.Valid()) return;
  if (idx < 0 || idx >= (int)m_mesh.vertices.size()) return;
  const auto& v = m_mesh.vertices[(size_t)idx];
  QPointF base = samplePosFromMesh(m_coarseMesh, v.u, v.v);
  if ((size_t)idx >= m_fineResiduals.size()) m_fineResiduals.resize((size_t)idx + 1, QPointF(0,0));
  m_fineResiduals[(size_t)idx] = QPointF(v.pos_x - (float)base.x(), v.pos_y - (float)base.y());
}

int MeshEditorWidget::findNearestVertex(const cir::Mesh& mesh, const QPointF& mousePx, float radiusPx) const {
  if (!mesh.Valid()) return -1;
  int best = -1;
  double bestD2 = radiusPx*radiusPx;

  for (int y=0; y<mesh.grid_h; ++y) {
    for (int x=0; x<mesh.grid_w; ++x) {
      const auto& v = mesh.vertices[(size_t)y*mesh.grid_w + x];
      QPointF p = posToPixel(v.pos_x, v.pos_y);
      double dx = p.x() - mousePx.x();
      double dy = p.y() - mousePx.y();
      double d2 = dx*dx + dy*dy;
      if (d2 < bestD2) { bestD2 = d2; best = (int)((size_t)y*mesh.grid_w + x); }
    }
  }
  return best;
}

void MeshEditorWidget::applySnap(float& x, float& y) const {
  if (!m_snap || !m_snap->isChecked()) return;
  const float step = (float)m_snapStep->value();
  if (step <= 0.0f) return;
  auto snap1 = [&](float v) {
    return std::round(v / step) * step;
  };
  x = snap1(x);
  y = snap1(y);
}

void MeshEditorWidget::applyConstraints(cir::Mesh& mesh, int vx, int vy, float& x, float& y) const {
  const int W = mesh.grid_w;
  const int H = mesh.grid_h;

  // Hard edge lock keeps boundary vertices on the default rectangular frame.
  if (m_lockEdges && m_lockEdges->isChecked() && isBoundary(mesh, vx, vy)) {
    float s = (float)vx / (float)(W - 1);
    float t = (float)vy / (float)(H - 1);
    x = 2.0f * s - 1.0f;
    y = 1.0f - 2.0f * t;
    return;
  }

  if (!m_constrain->isChecked()) {
    x = std::clamp(x, -1.0f, 1.0f);
    y = std::clamp(y, -1.0f, 1.0f);
    return;
  }
  const float eps = 0.0005f;

  // Constrain x between neighbors in same row to keep monotonic
  if (vx > 0) {
    float left = mesh.vertices[(size_t)vy*W + (vx-1)].pos_x + eps;
    x = std::max(x, left);
  }
  if (vx < W - 1) {
    float right = mesh.vertices[(size_t)vy*W + (vx+1)].pos_x - eps;
    x = std::min(x, right);
  }

  // Constrain y between neighbors in same column (note: y index increases downward; pos_y decreases)
  if (vy > 0) {
    float up = mesh.vertices[(size_t)(vy-1)*W + vx].pos_y - eps; // above has larger y (closer to +1)
    y = std::min(y, up);
  }
  if (vy < H - 1) {
    float down = mesh.vertices[(size_t)(vy+1)*W + vx].pos_y + eps; // below has smaller y (closer to -1)
    y = std::max(y, down);
  }

  // Clamp to NDC bounds
  x = std::clamp(x, -1.0f, 1.0f);
  y = std::clamp(y, -1.0f, 1.0f);
}

bool MeshEditorWidget::isPinned(int idx, int vx, int vy) const {
  if (m_lockEdges && m_lockEdges->isChecked() && isBoundary(m_mesh, vx, vy)) return true;
  if (idx < 0 || idx >= (int)m_pinned.size()) return false;
  return m_pinned[(size_t)idx];
}

void MeshEditorWidget::drawScanOverlay(QPainter& p, const QRectF& viewport) const {
  if (!m_scanOverlay || !m_scanOverlay->isChecked()) return;
  const int spacing = std::max(4, m_scanSpacing ? m_scanSpacing->value() : 32);
  const int alpha = std::clamp((int)std::round((m_scanOpacity ? m_scanOpacity->value() : 0.25) * 255.0), 0, 255);
  if (alpha <= 0) return;

  const int pattern = m_scanPattern ? m_scanPattern->currentIndex() : 0;
  const int offset = (m_scanAnimate && m_scanAnimate->isChecked()) ? (m_scanPhase % spacing) : 0;

  p.save();
  p.setClipRect(viewport);
  if (pattern == 4) {
    const bool vertical = !m_scanSweepAxis || m_scanSweepAxis->currentIndex() == 0;
    const int sweepW = std::max(2, m_scanSweepWidth ? m_scanSweepWidth->value() : 56);
    if (vertical) {
      const int travel = std::max(1, (int)std::round(viewport.width()) + sweepW * 2);
      const int phase = (m_scanAnimate && m_scanAnimate->isChecked())
                          ? (m_scanPhase % travel)
                          : (travel / 2);
      const int x = (int)std::round(viewport.left()) - sweepW + phase;
      p.fillRect(viewport, QColor(0, 0, 0, alpha / 3));
      p.fillRect(QRect(x, (int)std::round(viewport.top()), sweepW, (int)std::round(viewport.height())),
                 QColor(0, 220, 255, alpha));
      p.setPen(QPen(QColor(255, 255, 255, std::min(255, alpha + 40)), 2));
      p.drawLine(QPointF((double)(x + sweepW / 2), viewport.top()),
                 QPointF((double)(x + sweepW / 2), viewport.bottom()));
    } else {
      const int travel = std::max(1, (int)std::round(viewport.height()) + sweepW * 2);
      const int phase = (m_scanAnimate && m_scanAnimate->isChecked())
                          ? (m_scanPhase % travel)
                          : (travel / 2);
      const int y = (int)std::round(viewport.top()) - sweepW + phase;
      p.fillRect(viewport, QColor(0, 0, 0, alpha / 3));
      p.fillRect(QRect((int)std::round(viewport.left()), y, (int)std::round(viewport.width()), sweepW),
                 QColor(0, 220, 255, alpha));
      p.setPen(QPen(QColor(255, 255, 255, std::min(255, alpha + 40)), 2));
      p.drawLine(QPointF(viewport.left(), (double)(y + sweepW / 2)),
                 QPointF(viewport.right(), (double)(y + sweepW / 2)));
    }
  } else if (pattern == 2) {
    // Checker
    const QColor cA(0, 180, 255, alpha);
    const QColor cB(255, 255, 255, alpha / 2);
    int row = 0;
    for (int y = (int)std::floor(viewport.top()) - spacing; y < (int)std::ceil(viewport.bottom()) + spacing; y += spacing, ++row) {
      int col = 0;
      for (int x = (int)std::floor(viewport.left()) - spacing + offset; x < (int)std::ceil(viewport.right()) + spacing; x += spacing, ++col) {
        const bool odd = ((row + col) & 1) != 0;
        p.fillRect(QRect(x, y, spacing, spacing), odd ? cA : cB);
      }
    }
  } else if (pattern == 3) {
    // Crosshatch
    p.setPen(QPen(QColor(0, 200, 255, alpha), 1));
    for (int x = (int)std::floor(viewport.left()) + offset; x <= (int)std::ceil(viewport.right()); x += spacing) {
      p.drawLine(QPointF((double)x, viewport.top()), QPointF((double)x, viewport.bottom()));
    }
    p.setPen(QPen(QColor(255, 255, 255, alpha / 2), 1));
    for (int y = (int)std::floor(viewport.top()) + offset; y <= (int)std::ceil(viewport.bottom()); y += spacing) {
      p.drawLine(QPointF(viewport.left(), (double)y), QPointF(viewport.right(), (double)y));
    }
  } else if (pattern == 1) {
    // Horizontal scan
    p.setPen(QPen(QColor(0, 220, 255, alpha), 1));
    for (int y = (int)std::floor(viewport.top()) + offset; y <= (int)std::ceil(viewport.bottom()); y += spacing) {
      p.drawLine(QPointF(viewport.left(), (double)y), QPointF(viewport.right(), (double)y));
    }
  } else {
    // Vertical scan
    p.setPen(QPen(QColor(0, 220, 255, alpha), 1));
    for (int x = (int)std::floor(viewport.left()) + offset; x <= (int)std::ceil(viewport.right()); x += spacing) {
      p.drawLine(QPointF((double)x, viewport.top()), QPointF((double)x, viewport.bottom()));
    }
  }
  p.restore();
}

void MeshEditorWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.fillRect(rect(), palette().window());

  QRectF viewport = viewportRect();
  if (viewport.width() <= 1.0 || viewport.height() <= 1.0) {
    return;
  }
  p.fillRect(viewport, QColor(10,10,10));
  drawScanOverlay(p, viewport);

  if (m_mesh.Valid()) {
    p.setRenderHint(QPainter::Antialiasing, true);

    // Optional coarse overlay (multi-res controls)
    if (m_coarseMesh.Valid() && m_showCoarse && m_showCoarse->isChecked()) {
      QPen pen(QColor(120, 140, 255, 160), 1, Qt::DashLine);
      p.setPen(pen);
      // Horizontal
      for (int y=0; y<m_coarseMesh.grid_h; ++y) {
        QPainterPath path;
        for (int x=0; x<m_coarseMesh.grid_w; ++x) {
          const auto& v = m_coarseMesh.vertices[(size_t)y*m_coarseMesh.grid_w + x];
          QPointF pt = posToPixel(v.pos_x, v.pos_y);
          if (x==0) path.moveTo(pt);
          else path.lineTo(pt);
        }
        p.drawPath(path);
      }
      // Vertical
      for (int x=0; x<m_coarseMesh.grid_w; ++x) {
        QPainterPath path;
        for (int y=0; y<m_coarseMesh.grid_h; ++y) {
          const auto& v = m_coarseMesh.vertices[(size_t)y*m_coarseMesh.grid_w + x];
          QPointF pt = posToPixel(v.pos_x, v.pos_y);
          if (y==0) path.moveTo(pt);
          else path.lineTo(pt);
        }
        p.drawPath(path);
      }
      // Coarse points
      for (int y=0; y<m_coarseMesh.grid_h; ++y) {
        for (int x=0; x<m_coarseMesh.grid_w; ++x) {
          int idx = y*m_coarseMesh.grid_w + x;
          const auto& v = m_coarseMesh.vertices[(size_t)idx];
          QPointF pt = posToPixel(v.pos_x, v.pos_y);
          QColor c = (m_activeOnCoarse && idx == m_activeIndex) ? QColor(255,160,120) : QColor(160,200,255);
          p.setBrush(c);
          p.setPen(Qt::NoPen);
          p.drawEllipse(pt, 4.0, 4.0);
        }
      }
    }

    // Fine grid
    p.setPen(QPen(QColor(0, 200, 200, 160), 1));

    for (int y=0; y<m_mesh.grid_h; ++y) {
      QPainterPath path;
      for (int x=0; x<m_mesh.grid_w; ++x) {
        const auto& v = m_mesh.vertices[(size_t)y*m_mesh.grid_w + x];
        QPointF pt = posToPixel(v.pos_x, v.pos_y);
        if (x==0) path.moveTo(pt);
        else path.lineTo(pt);
      }
      p.drawPath(path);
    }

    for (int x=0; x<m_mesh.grid_w; ++x) {
      QPainterPath path;
      for (int y=0; y<m_mesh.grid_h; ++y) {
        const auto& v = m_mesh.vertices[(size_t)y*m_mesh.grid_w + x];
        QPointF pt = posToPixel(v.pos_x, v.pos_y);
        if (y==0) path.moveTo(pt);
        else path.lineTo(pt);
      }
      p.drawPath(path);
    }

    // Points
    for (int y=0; y<m_mesh.grid_h; ++y) {
      for (int x=0; x<m_mesh.grid_w; ++x) {
        int idx = y*m_mesh.grid_w + x;
        const auto& v = m_mesh.vertices[(size_t)idx];
        QPointF pt = posToPixel(v.pos_x, v.pos_y);
        const bool pinned = idx >=0 && idx < (int)m_pinned.size() && m_pinned[(size_t)idx];
        const bool edgeLocked = m_lockEdges && m_lockEdges->isChecked() && isBoundary(m_mesh, x, y);
        QColor c;
        if (!m_activeOnCoarse && idx == m_activeIndex) c = QColor(255,120,120);
        else if (edgeLocked) c = QColor(180,180,180);
        else if (pinned) c = QColor(130,190,255);
        else c = QColor(255,255,0);
        p.setBrush(c);
        p.setPen(Qt::NoPen);
        p.drawEllipse(pt, 4.5, 4.5);
      }
    }

    // Border
    p.setPen(QPen(QColor(255,255,255,80), 1));
    p.setBrush(Qt::NoBrush);
    p.drawRect(viewport.adjusted(1,1,-1,-1));
  } else {
    p.setPen(Qt::white);
    p.drawText(viewport, Qt::AlignCenter, "No mesh loaded");
  }
}

void MeshEditorWidget::mousePressEvent(QMouseEvent* e) {
  if (!m_mesh.Valid()) return;
  if (m_pinned.size() != m_mesh.vertices.size()) ensurePinStorage();
  QRectF view = viewportRect();
  if (view.width() <= 1.0 || view.height() <= 1.0 || !view.contains(e->pos())) {
    return;
  }
  const float pickRadius = 18.0f * (float)devicePixelRatioF();

  if (e->button() == Qt::RightButton) {
    int idx = findNearestVertex(m_mesh, e->pos(), pickRadius);
    if (idx >= 0) {
      int vx = idx % m_mesh.grid_w;
      int vy = idx / m_mesh.grid_w;
      if (!(m_lockEdges && m_lockEdges->isChecked() && isBoundary(m_mesh, vx, vy))) {
        bool nowPinned = !(idx < (int)m_pinned.size() && m_pinned[(size_t)idx]);
        if ((size_t)idx >= m_pinned.size()) m_pinned.resize((size_t)idx+1, false);
        m_pinned[(size_t)idx] = nowPinned;
        if ((size_t)idx < m_autoEdgePins.size()) m_autoEdgePins[(size_t)idx] = false;
        setDiagnosticText(diagnosticForVertex(m_mesh, idx, false));
        update();
      }
    }
    return;
  }

  if (e->button() != Qt::LeftButton) return;

  if (editingCoarse()) {
    m_activeIndex = findNearestVertex(m_coarseMesh, e->pos(), pickRadius);
    m_activeOnCoarse = true;
    m_dragging = (m_activeIndex >= 0);
    if (m_dragging) {
      setDiagnosticText(diagnosticForVertex(m_coarseMesh, m_activeIndex, true));
      grabMouse();
      update();
    } else {
      setDiagnosticText("Diagnostics: no coarse vertex selected.");
    }
    return;
  }

  m_activeIndex = findNearestVertex(m_mesh, e->pos(), pickRadius);
  m_activeOnCoarse = false;
  if (m_activeIndex >= 0) {
    int vx = m_activeIndex % m_mesh.grid_w;
    int vy = m_activeIndex / m_mesh.grid_w;
    setDiagnosticText(diagnosticForVertex(m_mesh, m_activeIndex, false));
    if (isPinned(m_activeIndex, vx, vy)) {
      m_activeIndex = -1;
      return;
    }
    m_dragging = true;
    grabMouse();
    update();
  }
  if (m_activeIndex < 0) setDiagnosticText("Diagnostics: no vertex selected.");
}

// void MeshEditorWidget::mouseMoveEvent(QMouseEvent* e) {
//   if (!m_mesh.Valid()) return;
//   QRectF view = viewportRect();
//   if (view.width() <= 1.0 || view.height() <= 1.0) return;
//   const float hoverRadius = 14.0f * (float)devicePixelRatioF();

//   if (!m_dragging || m_activeIndex < 0) {
//     // hover highlight
//     if (!view.contains(e->pos())) {
//       if (m_activeIndex != -1 || m_activeOnCoarse) {
//         m_activeIndex = -1;
//         m_activeOnCoarse = false;
//         update();
//       }
//       return;
//     }
//     const bool coarseHover = editingCoarse();
//     int hover = coarseHover ? findNearestVertex(m_coarseMesh, e->pos(), hoverRadius)
//                             : findNearestVertex(m_mesh, e->pos(), hoverRadius);
//     if (hover != m_activeIndex || coarseHover != m_activeOnCoarse) {
//       m_activeIndex = hover;
//       m_activeOnCoarse = coarseHover;
//       update();
//     }
//     return;
//   }

//   if (m_activeOnCoarse && editingCoarse()) {
//     int idx = m_activeIndex;
//     if (idx < 0 || idx >= (int)m_coarseMesh.vertices.size()) {
//       m_dragging = false;
//       m_activeIndex = -1;
//       m_activeOnCoarse = false;
//       if (QWidget::mouseGrabber() == this) releaseMouse();
//       return;
//     }
//     int vx = idx % m_coarseMesh.grid_w;
//     int vy = idx / m_coarseMesh.grid_w;

//     float nx, ny;
//     pixelToPos(e->pos(), nx, ny);
//     applySnap(nx, ny);
//     applyConstraints(m_coarseMesh, vx, vy, nx, ny);

//     auto& v = m_coarseMesh.vertices[(size_t)idx];
//     v.pos_x = nx;
//     v.pos_y = ny;

//     applyCoarseDeformation();
//     return;
//   }

//   int idx = m_activeIndex;
//   if (idx < 0 || idx >= (int)m_mesh.vertices.size()) {
//     m_dragging = false;
//     m_activeIndex = -1;
//     m_activeOnCoarse = false;
//     if (QWidget::mouseGrabber() == this) releaseMouse();
//     return;
//   }
//   int vx = idx % m_mesh.grid_w;
//   int vy = idx / m_mesh.grid_w;
//   if (isPinned(idx, vx, vy)) {
//     m_dragging = false;
//     return;
//   }

//   float nx, ny;
//   pixelToPos(e->pos(), nx, ny);
//   applySnap(nx, ny);
//   applyConstraints(m_mesh, vx, vy, nx, ny);

//   auto& v = m_mesh.vertices[(size_t)idx];
//   v.pos_x = nx;
//   v.pos_y = ny;

//   refreshResidualForVertex(idx);
//   emit meshChanged();
//   update();
// }
void MeshEditorWidget::mouseMoveEvent(QMouseEvent* e) {
  if (!m_mesh.Valid()) return;
  QRectF view = viewportRect();
  if (view.width() <= 1.0 || view.height() <= 1.0) return;
  const float hoverRadius = 14.0f * (float)devicePixelRatioF();

  if (!m_dragging || m_activeIndex < 0) {
    // hover highlight - کد موجود بدون تغییر
    const bool coarseHover = editingCoarse();
    int hover = coarseHover ? findNearestVertex(m_coarseMesh, e->pos(), hoverRadius)
                            : findNearestVertex(m_mesh, e->pos(), hoverRadius);
    if (hover != m_activeIndex || coarseHover != m_activeOnCoarse) {
      m_activeIndex = hover;
      m_activeOnCoarse = coarseHover;
      update();
    }
    return;
  }

  // Dragging coarse mesh
  if (m_activeOnCoarse && editingCoarse()) {
    int idx = m_activeIndex;
    if (idx < 0 || idx >= (int)m_coarseMesh.vertices.size()) {
      m_dragging = false;
      m_activeIndex = -1;
      m_activeOnCoarse = false;
      if (QWidget::mouseGrabber() == this) releaseMouse();
      return;
    }
    int vx = idx % m_coarseMesh.grid_w;
    int vy = idx / m_coarseMesh.grid_w;

    float nx, ny;
    pixelToPos(e->pos(), nx, ny);
    applySnap(nx, ny);
    applyConstraints(m_coarseMesh, vx, vy, nx, ny);

    auto& v = m_coarseMesh.vertices[(size_t)idx];
    v.pos_x = nx;
    v.pos_y = ny;

    applyCoarseDeformation();
    
    emit meshChangedLive(idx);  // ← اضافه شد
    return;
  }

  // Dragging full-resolution mesh
  int idx = m_activeIndex;
  if (idx < 0 || idx >= (int)m_mesh.vertices.size()) {
    m_dragging = false;
    m_activeIndex = -1;
    m_activeOnCoarse = false;
    if (QWidget::mouseGrabber() == this) releaseMouse();
    return;
  }
  int vx = idx % m_mesh.grid_w;
  int vy = idx / m_mesh.grid_w;
  if (isPinned(idx, vx, vy)) {
    m_dragging = false;
    return;
  }

  float nx, ny;
  pixelToPos(e->pos(), nx, ny);
  applySnap(nx, ny);
  applyConstraints(m_mesh, vx, vy, nx, ny);

  auto& v = m_mesh.vertices[(size_t)idx];
  v.pos_x = nx;
  v.pos_y = ny;
  emit meshChangedLive(idx);  // ← اضافه شد
}

void MeshEditorWidget::mouseReleaseEvent(QMouseEvent* e) {
  if (e->button() == Qt::LeftButton) {
    m_dragging = false;
    releaseMouse();
  }
}

void MeshEditorWidget::onResetPos() {
  if (!m_defaultMesh.Valid() || !m_mesh.Valid()) return;
  for (size_t i=0; i<m_mesh.vertices.size(); ++i) {
    m_mesh.vertices[i].pos_x = m_defaultMesh.vertices[i].pos_x;
    m_mesh.vertices[i].pos_y = m_defaultMesh.vertices[i].pos_y;
  }
  rebuildCoarseState();
  refreshResiduals();
  emit meshChanged();
  update();
}

void MeshEditorWidget::onResetUV() {
  if (!m_defaultMesh.Valid() || !m_mesh.Valid()) return;
  for (size_t i=0; i<m_mesh.vertices.size(); ++i) {
    m_mesh.vertices[i].u = m_defaultMesh.vertices[i].u;
    m_mesh.vertices[i].v = m_defaultMesh.vertices[i].v;
  }
  emit meshChanged();
  update();
}

void MeshEditorWidget::onSmooth() {
  if (!m_mesh.Valid()) return;

  const int iters = m_smoothIters->value();
  const float lambda = (float)m_smoothLambda->value();
  const bool keepBoundary = m_preserveBoundary && m_preserveBoundary->isChecked();

  const int W = m_mesh.grid_w;
  const int H = m_mesh.grid_h;

  std::vector<cir::MeshVertex> cur = m_mesh.vertices;
  std::vector<cir::MeshVertex> nxt = m_mesh.vertices;

  for (int iter=0; iter<iters; ++iter) {
    for (int y=0; y<H; ++y) {
      for (int x=0; x<W; ++x) {
        const int i = y*W + x;
        const bool boundary = (x==0 || y==0 || x==W-1 || y==H-1);
        if (isPinned(i, x, y) || (keepBoundary && boundary)) {
          nxt[(size_t)i] = cur[(size_t)i];
          continue;
        }
        if (boundary) { nxt[(size_t)i] = cur[(size_t)i]; continue; }

        const auto& v = cur[(size_t)i];
        const auto& vl = cur[(size_t)(y*W + (x-1))];
        const auto& vr = cur[(size_t)(y*W + (x+1))];
        const auto& vu = cur[(size_t)((y-1)*W + x)];
        const auto& vd = cur[(size_t)((y+1)*W + x)];

        float ax = (vl.pos_x + vr.pos_x + vu.pos_x + vd.pos_x) * 0.25f;
        float ay = (vl.pos_y + vr.pos_y + vu.pos_y + vd.pos_y) * 0.25f;

        const float w = lambda * weightForVertex(v);
        nxt[(size_t)i].pos_x = v.pos_x + w * (ax - v.pos_x);
        nxt[(size_t)i].pos_y = v.pos_y + w * (ay - v.pos_y);
      }
    }
    cur.swap(nxt);
  }

  if (m_constrain && m_constrain->isChecked()) {
    cir::Mesh constrained = m_mesh;
    constrained.vertices = cur;
    for (int y=0; y<H; ++y) {
      for (int x=0; x<W; ++x) {
        const int i = y*W + x;
        const bool boundary = (x==0 || y==0 || x==W-1 || y==H-1);
        if (isPinned(i, x, y) || (keepBoundary && boundary)) continue;

        float nx = constrained.vertices[(size_t)i].pos_x;
        float ny = constrained.vertices[(size_t)i].pos_y;
        applyConstraints(constrained, x, y, nx, ny);
        constrained.vertices[(size_t)i].pos_x = nx;
        constrained.vertices[(size_t)i].pos_y = ny;
      }
    }
    cur.swap(constrained.vertices);
  }

  m_mesh.vertices = cur;
  rebuildCoarseState();
  emit meshChanged();
  update();
}

void MeshEditorWidget::onLoadWeightMap() {
  QString file = QFileDialog::getOpenFileName(this, "Load smoothing weight map (grayscale)", {}, "Images (*.png *.jpg *.jpeg *.bmp *.tif)");
  if (file.isEmpty()) return;
  QImage img(file);
  if (img.isNull()) return;
  m_weightMap = img.convertToFormat(QImage::Format_Grayscale8);
  m_hasWeightMap = !m_weightMap.isNull();
  m_weightPath = file;
  QFileInfo fi(file);
  m_weightInfo->setText(QString("Weight map: %1 (%2x%3)").arg(fi.fileName()).arg(m_weightMap.width()).arg(m_weightMap.height()));
}

void MeshEditorWidget::onClearWeightMap() {
  m_weightMap = QImage();
  m_hasWeightMap = false;
  m_weightPath.clear();
  if (m_weightInfo) m_weightInfo->setText("Weight map: none");
}

void MeshEditorWidget::onToggleLockEdges(int) {
  applyEdgePinning();
  if (m_lockEdges && m_lockEdges->isChecked() && m_defaultMesh.Valid() && m_mesh.Valid()) {
    // Snap boundary back to default frame.
    for (int y=0; y<m_mesh.grid_h; ++y) {
      for (int x=0; x<m_mesh.grid_w; ++x) {
        if (!isBoundary(m_mesh, x, y)) continue;
        const int idx = y*m_mesh.grid_w + x;
        if ((size_t)idx < m_defaultMesh.vertices.size()) {
          m_mesh.vertices[(size_t)idx].pos_x = m_defaultMesh.vertices[(size_t)idx].pos_x;
          m_mesh.vertices[(size_t)idx].pos_y = m_defaultMesh.vertices[(size_t)idx].pos_y;
        }
      }
    }
  }
  rebuildCoarseState();
  emit meshChanged();
  update();
}

void MeshEditorWidget::onCoarseGridChanged() {
  rebuildCoarseState();
  if (m_activeOnCoarse &&
      (m_activeIndex < 0 || m_activeIndex >= (int)m_coarseMesh.vertices.size())) {
    m_activeIndex = -1;
    m_activeOnCoarse = false;
    m_dragging = false;
    if (QWidget::mouseGrabber() == this) releaseMouse();
    setDiagnosticText("Diagnostics: coarse grid changed. Select a vertex again.");
  }
  update();
}

void MeshEditorWidget::onToggleEditMode(int) {
  m_activeIndex = -1;
  m_activeOnCoarse = false;
  setDiagnosticText("Diagnostics: mode changed. Click a vertex, then press Edit Diagnostics.");
  update();
}

void MeshEditorWidget::onScanOverlayChanged() {
  const bool sweepMode = m_scanPattern && m_scanPattern->currentIndex() == 4;
  if (m_scanSweepAxis) m_scanSweepAxis->setEnabled(sweepMode);
  if (m_scanSweepWidth) m_scanSweepWidth->setEnabled(sweepMode);
  if (m_scanSpacing) m_scanSpacing->setEnabled(!sweepMode);

  const bool run = m_scanOverlay && m_scanOverlay->isChecked() &&
                   m_scanAnimate && m_scanAnimate->isChecked();
  if (m_scanTimer) {
    if (run && !m_scanTimer->isActive()) m_scanTimer->start();
    if (!run && m_scanTimer->isActive()) m_scanTimer->stop();
  }
  update();
}

void MeshEditorWidget::onClearPins() {
  std::fill(m_pinned.begin(), m_pinned.end(), false);
  std::fill(m_autoEdgePins.begin(), m_autoEdgePins.end(), false);
  applyEdgePinning();
  setDiagnosticText("Diagnostics: all manual pins cleared.");
  update();
}

void MeshEditorWidget::onShowDiagnostics() {
  if (editingCoarse()) {
    setDiagnosticText(diagnosticForVertex(m_coarseMesh, m_activeIndex, true));
    return;
  }
  setDiagnosticText(diagnosticForVertex(m_mesh, m_activeIndex, false));
}

void MeshEditorWidget::onMeshResolutionEdited() {
  m_meshResUserEdited = true;
}

void MeshEditorWidget::onUseSuggestedResolution() {
  const QSize suggested = suggestedMeshResolution();
  if (m_meshResW && m_meshResH) {
    QSignalBlocker b1(m_meshResW);
    QSignalBlocker b2(m_meshResH);
    m_meshResW->setValue(suggested.width());
    m_meshResH->setValue(suggested.height());
  }
  m_meshResUserEdited = false;
  m_lastSuggestedW = suggested.width();
  m_lastSuggestedH = suggested.height();
}

void MeshEditorWidget::onApplyMeshResolution() {
  if (!m_meshResW || !m_meshResH) return;

  const int newW = m_meshResW->value();
  const int newH = m_meshResH->value();
  applyMeshResolution(newW, newH);
}

} // namespace calib_ui
