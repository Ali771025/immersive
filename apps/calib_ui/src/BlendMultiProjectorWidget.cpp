#include "BlendMultiProjectorWidget.hpp"

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QDoubleSpinBox>
#include <QMessageBox>
#include <QFileInfo>
#include <QPainter>
#include <QBuffer>
#include <QDebug>
#include <QPainterPath>
#include <QSignalBlocker>
#include <algorithm>
#include <cmath>

#include <filesystem>
#include <unordered_map>

#ifdef CIR_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
  #include <opencv2/core.hpp>
#endif

namespace calib_ui {

static void configureGrid(QGridLayout* grid) {
  grid->setContentsMargins(8, 6, 8, 6);
  grid->setHorizontalSpacing(8);
  grid->setVerticalSpacing(6);
  grid->setColumnStretch(1, 1);
}

static QLabel* makeFormLabel(const QString& text, QWidget* parent) {
  auto* label = new QLabel(text, parent);
  label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  return label;
}

struct ScopedUiSync {
  explicit ScopedUiSync(bool& flagRef) : flag(flagRef) { flag = true; }
  ~ScopedUiSync() { flag = false; }
  bool& flag;
};

BlendMultiProjectorWidget::BlendMultiProjectorWidget(QWidget* parent)
  : QWidget(parent) {

  auto* root = new QHBoxLayout(this);

  // Left controls
  auto* left = new QVBoxLayout();
  auto* box = new QGroupBox("Coverage + Blend Mask (Multi-projector)");
  auto* grid = new QGridLayout(box);
  configureGrid(grid);
  int row = 0;

  m_channelCombo = new QComboBox();
  grid->addWidget(makeFormLabel("Channel", box), row, 0);
  grid->addWidget(m_channelCombo, row, 1);
  ++row;

  m_covEnabled = new QCheckBox("Enabled (if off: full-rect coverage)");
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_covEnabled, row, 1);
  ++row;

  m_rampPx = new QSpinBox();
  m_rampPx->setRange(1, 2000);
  m_rampPx->setValue(200);
  grid->addWidget(makeFormLabel("Ramp width (px)", box), row, 0);
  grid->addWidget(m_rampPx, row, 1);
  ++row;

  m_curveCombo = new QComboBox();
  m_curveCombo->addItems({"smoothstep", "cosine", "linear"});
  grid->addWidget(makeFormLabel("Ramp curve", box), row, 0);
  grid->addWidget(m_curveCombo, row, 1);
  ++row;

  m_priority = new QDoubleSpinBox();
  m_priority->setRange(0.0, 4.0);
  m_priority->setSingleStep(0.05);
  m_priority->setDecimals(2);
  m_priority->setValue(1.0);
  grid->addWidget(makeFormLabel("Priority (dimmer -> lower)", box), row, 0);
  grid->addWidget(m_priority, row, 1);
  ++row;

  auto* lbl = new QLabel("Insert point: double click on curve\nDelete point: select anchor + Del");
  lbl->setWordWrap(true);
  grid->addWidget(makeFormLabel("Editor help", box), row, 0);
  grid->addWidget(lbl, row, 1);
  ++row;

  m_btnInitRect = new QPushButton("Init Rect (for this channel)");
  m_btnClear = new QPushButton("Clear Path");
  m_btnAutoSmooth = new QPushButton("Auto Smooth Handles (Catmull-Rom)");
  m_btnGenerate = new QPushButton("Generate & Save Masks (All channels)");
  m_btnPreviewSum = new QPushButton("Preview Σw (sum heatmap)");
  m_btnGenerate->setToolTip("Build and save blend masks for all channels.");
  m_btnPreviewSum->setToolTip("Preview the sum of all channel weights (Σw) to spot normalization issues.");

  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnInitRect, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnClear, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnAutoSmooth, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnGenerate, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnPreviewSum, row, 1);
  ++row;

#ifndef CIR_HAS_OPENCV
  auto* warn = new QLabel("OpenCV not found at build time.\nMask generation requires OpenCV (distanceTransform).");
  warn->setWordWrap(true);
  warn->setStyleSheet("color: orange;");
  grid->addWidget(makeFormLabel("Warning", box), row, 0);
  grid->addWidget(warn, row, 1);
  ++row;
  m_btnGenerate->setEnabled(false);
  m_btnPreviewSum->setEnabled(false);
#endif

  left->addWidget(box);

  auto* guideBox = new QGroupBox("What to do on this page");
  auto* guideLay = new QVBoxLayout(guideBox);
  auto* workflow = new QLabel(
    "1) Select each channel and define its coverage.\n"
    "2) Keep coverage enabled for custom regions, or disable for full-rect.\n"
    "3) Tune ramp width/curve/priority.\n"
    "4) Click \"Generate & Save Masks (All channels)\".\n"
    "5) Check \"Mask\" + \"Σw\" previews, then save/export project.");
  workflow->setWordWrap(true);
  m_nextAction = new QLabel();
  m_nextAction->setWordWrap(true);
  m_nextAction->setStyleSheet(
    "background: #eef6ff;"
    "border: 1px solid #c9d9f2;"
    "border-radius: 4px;"
    "padding: 6px;"
    "font-weight: 600;"
    "color: #1f3558;");
  guideLay->addWidget(workflow);
  guideLay->addWidget(m_nextAction);
  left->addWidget(guideBox);

  // previews
  auto* prevBox = new QGroupBox("Preview");
  auto* prevLay = new QVBoxLayout(prevBox);
  m_previewMask = new QLabel();
  m_previewMask->setMinimumSize(240, 160);
  m_previewMask->setAlignment(Qt::AlignCenter);
  m_previewMask->setStyleSheet("background: #111; border: 1px solid #333;");
  prevLay->addWidget(new QLabel("Mask (selected channel)"));
  prevLay->addWidget(m_previewMask);

  m_previewSum = new QLabel();
  m_previewSum->setMinimumSize(240, 160);
  m_previewSum->setAlignment(Qt::AlignCenter);
  m_previewSum->setStyleSheet("background: #111; border: 1px solid #333;");
  prevLay->addWidget(new QLabel("Σw heatmap (all channels)"));
  prevLay->addWidget(m_previewSum);

  left->addWidget(prevBox);
  left->addStretch(1);

  // Right editor
  m_editor = new BezierPathEditorWidget();
  m_editor->setMinimumSize(560, 420);

  root->addLayout(left, 0);
  root->addWidget(m_editor, 1);

  connect(m_channelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, &BlendMultiProjectorWidget::onChannelChanged);

  auto dirty = [this]() {
    if (m_syncingUi) return;
    syncChannelFromUi(m_activeIdx);
    invalidateGeneratedMasks("Masks need regeneration");
    refreshMaskPreview();
    refreshGuidance();
    emit projectDataChanged();
  };

  connect(m_covEnabled, &QCheckBox::toggled, this, dirty);
  connect(m_rampPx, QOverload<int>::of(&QSpinBox::valueChanged), this, dirty);
  connect(m_curveCombo, &QComboBox::currentTextChanged, this, dirty);
  connect(m_priority, QOverload<double>::of(&QDoubleSpinBox::valueChanged), this, dirty);

  connect(m_btnInitRect, &QPushButton::clicked, this, &BlendMultiProjectorWidget::onInitRect);
  connect(m_btnClear, &QPushButton::clicked, this, &BlendMultiProjectorWidget::onClear);
  connect(m_btnAutoSmooth, &QPushButton::clicked, this, &BlendMultiProjectorWidget::onAutoSmooth);
  connect(m_btnGenerate, &QPushButton::clicked, this, &BlendMultiProjectorWidget::onGenerateMasks);
  connect(m_btnPreviewSum, &QPushButton::clicked, this, &BlendMultiProjectorWidget::onPreviewSum);

  connect(m_editor, &BezierPathEditorWidget::pathChanged, this, dirty);
  refreshMaskPreview();
  onPreviewSum();
  refreshGuidance();
}

void BlendMultiProjectorWidget::setProjectDir(const QString& dir) {
  m_projectDir = dir;
  refreshGuidance();
}

void BlendMultiProjectorWidget::setProject(const cir::Project& project) {
  const std::string prevActiveId =
    (m_activeIdx >= 0 && m_activeIdx < (int)m_project.channels.size())
      ? m_project.channels[(size_t)m_activeIdx].id
      : std::string{};

  m_project = project;
  m_state.clear();
  m_state.reserve(project.channels.size());

  int nextActive = -1;
  {
    QSignalBlocker comboBlocker(m_channelCombo);
    m_channelCombo->clear();
    for (int i = 0; i < (int)project.channels.size(); ++i) {
      const auto& ch = project.channels[(size_t)i];
      m_channelCombo->addItem(QString::fromStdString(ch.id));
      if (!prevActiveId.empty() && ch.id == prevActiveId) nextActive = i;
      ChannelUiState s;
      s.coverage = ch.coverage;
      s.gen = ch.blend_gen;
      s.blend = ch.blend;
      m_state.push_back(s);
    }

    if (!m_state.empty()) {
      if (nextActive < 0) nextActive = std::clamp(m_activeIdx, 0, (int)m_state.size() - 1);
      m_activeIdx = nextActive;
      m_channelCombo->setCurrentIndex(m_activeIdx);
    } else {
      m_activeIdx = -1;
      m_channelCombo->setCurrentIndex(-1);
    }
  }

  m_lastMasks.clear();
  if (m_activeIdx >= 0) {
    syncUiFromChannel(m_activeIdx);
  } else {
    ScopedUiSync uiSync(m_syncingUi);
    m_editor->setBackgroundPaths({});
    m_editor->setActivePath(cir::BezierPath{});
  }
  refreshMaskPreview();
  onPreviewSum();
  refreshGuidance();
}

void BlendMultiProjectorWidget::updateProjectMetadata(const cir::Project& project) {
  const std::string prevActiveId =
    (m_activeIdx >= 0 && m_activeIdx < (int)m_project.channels.size())
      ? m_project.channels[(size_t)m_activeIdx].id
      : std::string{};

  std::unordered_map<std::string, ChannelUiState> stateById;
  stateById.reserve(m_state.size());
  const size_t oldCount = std::min(m_state.size(), m_project.channels.size());
  for (size_t i = 0; i < oldCount; ++i) {
    stateById[m_project.channels[i].id] = m_state[i];
  }

  m_project = project;

  std::vector<ChannelUiState> remapped;
  remapped.reserve(project.channels.size());
  int nextActive = -1;

  {
    QSignalBlocker comboBlocker(m_channelCombo);
    m_channelCombo->clear();
    for (int i = 0; i < (int)project.channels.size(); ++i) {
      const auto& ch = project.channels[(size_t)i];
      m_channelCombo->addItem(QString::fromStdString(ch.id));
      if (!prevActiveId.empty() && ch.id == prevActiveId) nextActive = i;

      auto it = stateById.find(ch.id);
      if (it != stateById.end()) {
        ChannelUiState s = it->second;
        s.blend = ch.blend; // keep metadata from project
        remapped.push_back(s);
      } else {
        ChannelUiState s;
        s.coverage = ch.coverage;
        s.gen = ch.blend_gen;
        s.blend = ch.blend;
        remapped.push_back(s);
      }
    }

    m_state.swap(remapped);
    if (!m_state.empty()) {
      if (nextActive < 0) nextActive = std::clamp(m_activeIdx, 0, (int)m_state.size() - 1);
      m_activeIdx = nextActive;
      m_channelCombo->setCurrentIndex(m_activeIdx);
    } else {
      m_activeIdx = -1;
      m_channelCombo->setCurrentIndex(-1);
    }
  }

  bool masksInvalid = ((int)m_lastMasks.size() != (int)m_project.channels.size());
  if (!masksInvalid) {
    for (int i = 0; i < (int)m_lastMasks.size(); ++i) {
      const auto& img = m_lastMasks[(size_t)i];
      const auto& ch = m_project.channels[(size_t)i];
      if (img.isNull() || img.width() != ch.output.width || img.height() != ch.output.height) {
        masksInvalid = true;
        break;
      }
    }
  }
  if (masksInvalid) {
    invalidateGeneratedMasks("Masks need regeneration (project metadata changed)");
  }

  if (m_activeIdx >= 0) {
    syncUiFromChannel(m_activeIdx);
  } else {
    ScopedUiSync uiSync(m_syncingUi);
    m_editor->setBackgroundPaths({});
    m_editor->setActivePath(cir::BezierPath{});
  }
  refreshMaskPreview();
  onPreviewSum();
  refreshGuidance();
}

void BlendMultiProjectorWidget::applyToProject(cir::Project& project) const {
  // Copy back coverage + blend_gen and generated blend path.
  for (size_t i=0; i<project.channels.size() && i<m_state.size(); ++i) {
    project.channels[i].coverage = m_state[i].coverage;
    project.channels[i].blend_gen = m_state[i].gen;
    if (!m_state[i].blend.path.empty()) {
      project.channels[i].blend.path = m_state[i].blend.path;
    }
  }
}

void BlendMultiProjectorWidget::setActiveChannelIndex(int idx) {
  if (idx < 0 || idx >= m_channelCombo->count()) return;
  m_channelCombo->setCurrentIndex(idx);
}

void BlendMultiProjectorWidget::syncUiFromChannel(int idx) {
  if (idx < 0 || idx >= (int)m_state.size()) return;

  const auto& st = m_state[(size_t)idx];
  ScopedUiSync uiSync(m_syncingUi);
  QSignalBlocker b0(m_covEnabled);
  QSignalBlocker b1(m_rampPx);
  QSignalBlocker b2(m_curveCombo);
  QSignalBlocker b3(m_priority);

  m_covEnabled->setChecked(st.coverage.enabled);
  m_rampPx->setValue(st.gen.ramp_px);
  int ci = m_curveCombo->findText(QString::fromStdString(st.gen.curve));
  if (ci >= 0) m_curveCombo->setCurrentIndex(ci);
  m_priority->setValue(st.gen.priority);

  // background paths
  std::vector<cir::BezierPath> bg;
  bg.reserve(m_state.size());
  for (int i=0; i<(int)m_state.size(); ++i) {
    if (i == idx) continue;
    if (m_state[(size_t)i].coverage.enabled && m_state[(size_t)i].coverage.path.anchors.size() >= 3) {
      bg.push_back(m_state[(size_t)i].coverage.path);
    }
  }
  m_editor->setBackgroundPaths(bg);

  // active path
  m_editor->setActivePath(st.coverage.path);
}

void BlendMultiProjectorWidget::syncChannelFromUi(int idx) {
  if (idx < 0 || idx >= (int)m_state.size()) return;

  auto& st = m_state[(size_t)idx];
  st.coverage.enabled = m_covEnabled->isChecked();
  st.coverage.path = m_editor->activePath();

  st.gen.ramp_px = m_rampPx->value();
  st.gen.curve = m_curveCombo->currentText().toStdString();
  st.gen.normalize = true;
  st.gen.priority = (float)m_priority->value();
}

void BlendMultiProjectorWidget::onChannelChanged(int idx) {
  if (m_syncingUi) return;
  if (idx < 0 || idx >= (int)m_state.size()) return;

  // Save old active edits, then switch.
  syncChannelFromUi(m_activeIdx);
  m_activeIdx = idx;
  syncUiFromChannel(m_activeIdx);
  refreshMaskPreview();
  refreshGuidance();
}

void BlendMultiProjectorWidget::onInitRect() {
  m_editor->initRectangle();
}

void BlendMultiProjectorWidget::onClear() {
  m_editor->clear();
}
void BlendMultiProjectorWidget::onAutoSmooth() {
  // Convert current anchor control points into a smooth cubic Bezier spline (Catmull-Rom -> Bezier).
  cir::BezierPath p = m_editor->activePath();
  const int n = (int)p.anchors.size();
  if (n < 3) return;

  const bool closed = p.closed;

  auto P = [&](int i) -> cir::Vec2f {
    if (closed) {
      int ii = (i % n + n) % n;
      return p.anchors[(size_t)ii].p;
    }
    if (i < 0) return p.anchors.front().p;
    if (i >= n) return p.anchors.back().p;
    return p.anchors[(size_t)i].p;
  };

  constexpr float tension = 1.0f; // 1.0 = classic Catmull-Rom
  const float s = tension / 6.0f;

  for (int i=0; i<n; ++i) {
    cir::Vec2f pm = P(i-1);
    cir::Vec2f pp = P(i+1);
    cir::Vec2f pi = P(i);

    cir::Vec2f d{ (pp.x - pm.x) * s, (pp.y - pm.y) * s };
    p.anchors[(size_t)i].handle_in  = { pi.x - d.x, pi.y - d.y };
    p.anchors[(size_t)i].handle_out = { pi.x + d.x, pi.y + d.y };
  }

  m_editor->setActivePath(p);
  syncChannelFromUi(m_activeIdx);
  invalidateGeneratedMasks("Masks need regeneration");
  refreshMaskPreview();
  refreshGuidance();
  emit projectDataChanged();
}

QString BlendMultiProjectorWidget::nextActionText() const {
  if (m_state.empty() || m_project.channels.empty()) {
    return "Next action: Add at least one channel in the Project tab, then return here.";
  }
  if (m_projectDir.isEmpty()) {
    return "Next action: Save the project first (File -> Save As) so mask files can be written to disk.";
  }

  const int count = std::min((int)m_state.size(), (int)m_project.channels.size());
  for (int i = 0; i < count; ++i) {
    const auto& cov = m_state[(size_t)i].coverage;
    if (cov.enabled && cov.path.anchors.size() < 3) {
      return QString("Next action: Channel \"%1\" has coverage enabled but not enough points. "
                     "Draw at least 3 points, or disable coverage for full-rect.")
        .arg(QString::fromStdString(m_project.channels[(size_t)i].id));
    }
  }

  bool hasGeneratedMask = false;
  for (const auto& img : m_lastMasks) {
    if (!img.isNull()) {
      hasGeneratedMask = true;
      break;
    }
  }
  if (!hasGeneratedMask) {
    return "Next action: Click \"Generate & Save Masks (All channels)\" to create blend masks.";
  }

  return "Next action: Verify the Mask and Σw previews. If they look correct, save or export the project.";
}

bool BlendMultiProjectorWidget::canGenerateMasks(QString* reason) const {
#ifndef CIR_HAS_OPENCV
  if (reason) {
    *reason = "OpenCV is not available in this build. Mask generation is disabled.";
  }
  return false;
#else
  if (m_state.empty() || m_project.channels.empty()) {
    if (reason) *reason = "Add at least one channel in the Project tab.";
    return false;
  }
  if (m_projectDir.isEmpty()) {
    if (reason) *reason = "Save the project first (File -> Save As).";
    return false;
  }

  const int count = std::min((int)m_state.size(), (int)m_project.channels.size());
  if (count <= 0) {
    if (reason) *reason = "No shared channel metadata is available for mask generation.";
    return false;
  }

  for (int i = 0; i < count; ++i) {
    const auto& st = m_state[(size_t)i];
    if (st.coverage.enabled && st.coverage.path.anchors.size() < 3) {
      if (reason) {
        *reason = QString("Channel \"%1\" needs at least 3 coverage points, or disable coverage.")
                    .arg(QString::fromStdString(m_project.channels[(size_t)i].id));
      }
      return false;
    }
    const auto& out = m_project.channels[(size_t)i].output;
    if (out.width <= 0 || out.height <= 0) {
      if (reason) {
        *reason = QString("Channel \"%1\" has invalid output size.")
                    .arg(QString::fromStdString(m_project.channels[(size_t)i].id));
      }
      return false;
    }
  }
  if (reason) reason->clear();
  return true;
#endif
}

void BlendMultiProjectorWidget::refreshGuidance() {
  if (!m_nextAction) return;
  m_nextAction->setText(nextActionText());
  if (!m_btnGenerate) return;

  QString reason;
  const bool enabled = canGenerateMasks(&reason);
  m_btnGenerate->setEnabled(enabled);
  if (enabled) {
    m_btnGenerate->setToolTip("Build and save blend masks for all channels.");
  } else {
    m_btnGenerate->setToolTip(reason);
  }
}

void BlendMultiProjectorWidget::refreshMaskPreview() {
  if (!m_previewMask) return;

  if (m_activeIdx >= 0 && m_activeIdx < (int)m_lastMasks.size() &&
      !m_lastMasks[(size_t)m_activeIdx].isNull()) {
    m_previewMask->setToolTip("Generated mask preview");
    m_previewMask->setText(QString());
    QPixmap pm = QPixmap::fromImage(
      m_lastMasks[(size_t)m_activeIdx].scaled(m_previewMask->size(), Qt::KeepAspectRatio));
    m_previewMask->setPixmap(pm);
    return;
  }

  if (m_activeIdx >= 0 && m_activeIdx < (int)m_state.size()) {
    const auto& cov = m_state[(size_t)m_activeIdx].coverage;
    if (cov.enabled && cov.path.anchors.size() < 3) {
      m_previewMask->setToolTip("Coverage is enabled but path is incomplete");
      m_previewMask->setPixmap(QPixmap());
      m_previewMask->setText("Coverage needs at least 3 points");
      return;
    }
    const int w = std::max(2, m_previewMask->width());
    const int h = std::max(2, m_previewMask->height());
    QImage covImg = rasterizeCoverageMask(cov, w, h);
    m_previewMask->setToolTip("Coverage preview (generated masks are not available)");
    m_previewMask->setText(QString());
    m_previewMask->setPixmap(QPixmap::fromImage(covImg.scaled(m_previewMask->size(), Qt::KeepAspectRatio)));
    return;
  }

  m_previewMask->setToolTip(QString());
  m_previewMask->setPixmap(QPixmap());
  m_previewMask->setText("No channel selected");
}

void BlendMultiProjectorWidget::invalidateGeneratedMasks(const QString& reason) {
  m_lastMasks.clear();
  if (m_previewSum) {
    m_previewSum->setPixmap(QPixmap());
    m_previewSum->setText(reason);
  }
  refreshGuidance();
}


QImage BlendMultiProjectorWidget::rasterizeCoverageMask(const cir::CoverageShape& cov, int w, int h) const {
  QImage img(w, h, QImage::Format_Grayscale8);
  img.fill(0);

  if (!cov.enabled) {
    // full rect coverage
    img.fill(255);
    return img;
  }
  if (cov.path.anchors.size() < 3) {
    // invalid custom coverage (needs at least 3 points)
    return img;
  }

  QPainterPath path;
  auto toPt = [&](const cir::Vec2f& v) {
    return QPointF(v.x * (w-1), v.y * (h-1));
  };

  const auto& a0 = cov.path.anchors[0];
  path.moveTo(toPt(a0.p));
  const int n = (int)cov.path.anchors.size();
  for (int i=0; i<n-1; ++i) {
    const auto& a = cov.path.anchors[i];
    const auto& b = cov.path.anchors[i+1];
    path.cubicTo(toPt(a.handle_out), toPt(b.handle_in), toPt(b.p));
  }
  if (cov.path.closed) {
    const auto& a = cov.path.anchors[n-1];
    const auto& b = cov.path.anchors[0];
    path.cubicTo(toPt(a.handle_out), toPt(b.handle_in), toPt(b.p));
    path.closeSubpath();
  }

  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, true);
  p.setPen(Qt::NoPen);
  p.setBrush(QColor(255,255,255));
  p.drawPath(path);
  p.end();

  return img;
}

static float applyCurve(const std::string& curve, float t) {
  t = std::max(0.0f, std::min(1.0f, t));
  if (curve == "linear") return t;
  if (curve == "cosine") {
    constexpr float kPi = 3.14159265358979323846f;
    return 0.5f - 0.5f*std::cos(kPi * t);
  }
  // smoothstep
  return t*t*(3.0f - 2.0f*t);
}

#ifdef CIR_HAS_OPENCV
static cv::Mat qimgToMatGray(const QImage& img) {
  QImage gray = img.convertToFormat(QImage::Format_Grayscale8);
  cv::Mat m(gray.height(), gray.width(), CV_8UC1, (void*)gray.bits(), gray.bytesPerLine());
  return m.clone();
}
#endif

void BlendMultiProjectorWidget::onGenerateMasks() {
#ifndef CIR_HAS_OPENCV
  QMessageBox::warning(this, "OpenCV Missing", "OpenCV is required for mask generation.");
  return;
#else
  syncChannelFromUi(m_activeIdx);

  QString blockedReason;
  if (!canGenerateMasks(&blockedReason)) {
    QMessageBox::information(this, "Cannot generate masks", blockedReason);
    return;
  }

  if (m_state.empty() || m_project.channels.empty()) return;
  const int C = std::min((int)m_state.size(), (int)m_project.channels.size());
  if ((int)m_state.size() != (int)m_project.channels.size()) {
    QMessageBox::warning(
      this,
      "Channel mismatch",
      "Internal channel state and project metadata are out of sync.\n"
      "Only the shared channel count will be generated.");
  }
  for (int i = 0; i < C; ++i) {
    const auto& st = m_state[(size_t)i];
    if (st.coverage.enabled && st.coverage.path.anchors.size() < 3) {
      QMessageBox::warning(
        this,
        "Invalid coverage path",
        QString("Channel \"%1\" has coverage enabled, but the path is incomplete.\n"
                "Add at least 3 anchor points or disable coverage for full-rect.")
          .arg(QString::fromStdString(m_project.channels[(size_t)i].id)));
      return;
    }
  }

  // Determine common output size (assume all same; otherwise use max and warn)
  int W = 0, H = 0;
  bool mismatch = false;
  for (int i = 0; i < C; ++i) {
    const auto& ch = m_project.channels[(size_t)i];
    if (W == 0) { W = ch.output.width; H = ch.output.height; }
    if (ch.output.width != W || ch.output.height != H) mismatch = true;
    W = std::max(W, ch.output.width);
    H = std::max(H, ch.output.height);
  }
  if (mismatch) {
    QMessageBox::information(this, "Resolution mismatch",
      "Channels have different output resolutions.\n"
      "Mask generation will use the maximum WxH among channels.\n"
      "For best results, keep all channels same output size.");
  }
  if (W <= 0 || H <= 0) {
    QMessageBox::warning(this, "Invalid output", "Output size is invalid.");
    return;
  }

  std::vector<QImage> insideQ(C);
  std::vector<cv::Mat> inside(C);
  std::vector<cv::Mat> dist(C);
  std::vector<cv::Mat> raw(C);

  // rasterize + distance transform
  for (int i=0; i<C; ++i) {
    insideQ[i] = rasterizeCoverageMask(m_state[i].coverage, W, H);
    inside[i] = qimgToMatGray(insideQ[i]);
    // Ensure binary mask 0/255
    cv::threshold(inside[i], inside[i], 127, 255, cv::THRESH_BINARY);

    // dist: only meaningful for inside pixels (non-zero). distTransform expects non-zero as foreground.
    cv::Mat dist32;
    cv::distanceTransform(inside[i], dist32, cv::DIST_L2, 3);
    dist[i] = dist32;

    raw[i] = cv::Mat(H, W, CV_32FC1);
    const int ramp = std::max(1, m_state[i].gen.ramp_px);
    const std::string curve = m_state[i].gen.curve;
    for (int y=0; y<H; ++y) {
      const float* drow = dist[i].ptr<float>(y);
      float* rrow = raw[i].ptr<float>(y);
      const uint8_t* mrow = inside[i].ptr<uint8_t>(y);
      for (int x=0; x<W; ++x) {
        if (mrow[x] == 0) { rrow[x] = 0.0f; continue; }
        float t = drow[x] / (float)ramp; // 0 at boundary -> 1 inside
        if (t > 1.0f) t = 1.0f;
        rrow[x] = applyCurve(curve, t);
      }
    }
  }

  // Build overlap graph (node=channel, edge=overlap) for multi-overlap weighting.
  std::vector<std::vector<uint8_t>> adj(C, std::vector<uint8_t>(C, 0));
  for (int i=0; i<C; ++i) adj[i][i] = 1;
  for (int i=0; i<C; ++i) {
    for (int j=i+1; j<C; ++j) {
      cv::Mat inter;
      cv::bitwise_and(inside[i], inside[j], inter);
      if (cv::countNonZero(inter) > 0) {
        adj[i][j] = 1;
        adj[j][i] = 1;
      }
    }
  }

  std::vector<float> priority(C, 1.0f);
  for (int i=0; i<C; ++i) priority[i] = std::max(0.0f, m_state[i].gen.priority);

  std::vector<cv::Mat> w(C);
  for (int i=0; i<C; ++i) w[i] = cv::Mat(H, W, CV_32FC1, cv::Scalar(0));

  std::vector<int> active;
  active.reserve(C);
  std::vector<float> base(C, 0.0f);
  std::vector<float> score(C, 0.0f);
  const float eps = 1e-6f;
  for (int y=0; y<H; ++y) {
    // pointers per channel
    std::vector<const uint8_t*> mptr(C);
    std::vector<const float*> rptr(C);
    std::vector<float*> wptr(C);
    for (int i=0; i<C; ++i) {
      mptr[i] = inside[i].ptr<uint8_t>(y);
      rptr[i] = raw[i].ptr<float>(y);
      wptr[i] = w[i].ptr<float>(y);
    }

    for (int x=0; x<W; ++x) {
      active.clear();
      for (int i=0; i<C; ++i) if (mptr[i][x]) active.push_back(i);

      if (active.empty()) {
        continue;
      }
      if (active.size() == 1) {
        wptr[active[0]][x] = 1.0f;
        continue;
      }

      for (int idx : active) {
        base[idx] = rptr[idx][x] * priority[idx];
        score[idx] = 1.0f;
      }

      for (size_t a=0; a<active.size(); ++a) {
        const int i = active[a];
        for (size_t b=a+1; b<active.size(); ++b) {
          const int j = active[b];
          if (!adj[i][j]) continue;
          const float bi = base[i];
          const float bj = base[j];
          const float denom = bi + bj;
          float wi = 0.0f;
          float wj = 0.0f;
          if (denom > eps) {
            wi = bi / denom;
            wj = bj / denom;
          } else {
            const float pi = priority[i];
            const float pj = priority[j];
            const float pden = pi + pj;
            if (pden > eps) {
              wi = pi / pden;
              wj = pj / pden;
            } else {
              wi = 0.5f;
              wj = 0.5f;
            }
          }
          score[i] *= wi;
          score[j] *= wj;
        }
      }

      float sumScore = 0.0f;
      for (int idx : active) sumScore += score[idx];

      if (sumScore <= eps) {
        float sumPriority = 0.0f;
        for (int idx : active) sumPriority += priority[idx];
        if (sumPriority <= eps) {
          const float eq = 1.0f / (float)active.size();
          for (int idx : active) wptr[idx][x] = eq;
        } else {
          const float inv = 1.0f / sumPriority;
          for (int idx : active) wptr[idx][x] = priority[idx] * inv;
        }
      } else {
        const float inv = 1.0f / sumScore;
        for (int idx : active) {
          float v = score[idx] * inv;
          v = std::max(0.0f, std::min(1.0f, v));
          wptr[idx][x] = v;
        }
      }
    }
  }

  // Convert to QImage + save to disk. Commit previews only if all saves succeed.
  std::vector<QImage> generatedMasks((size_t)C);

  if (m_projectDir.isEmpty()) {
    QMessageBox::warning(
      this,
      "Project not saved",
      "Project directory is not set.\n"
      "First save project (File -> Save As), then generate masks.");
    return;
  }

  for (int i=0; i<C; ++i) {
    QImage out(W, H, QImage::Format_Grayscale8);
    for (int y=0; y<H; ++y) {
      const float* row = w[i].ptr<float>(y);
      uint8_t* o = out.scanLine(y);
      for (int x=0; x<W; ++x) {
        float v = std::max(0.0f, std::min(1.0f, row[x]));
        o[x] = (uint8_t)std::lround(v * 255.0f);
      }
    }
    generatedMasks[(size_t)i] = out;

    // write to channel's blend.path if present, else default
    std::filesystem::path projDir = m_projectDir.toStdString();
    std::filesystem::path blendRel;
    if (m_project.channels[(size_t)i].blend.path.empty()) {
      blendRel = std::filesystem::path("channels") / m_project.channels[(size_t)i].id / "blend_mask.png";
      m_project.channels[(size_t)i].blend.path = blendRel.generic_string();
    } else {
      blendRel = std::filesystem::path(m_project.channels[(size_t)i].blend.path);
    }
    m_state[(size_t)i].blend.path = m_project.channels[(size_t)i].blend.path;

    std::filesystem::path dst = projDir / blendRel;
    std::filesystem::create_directories(dst.parent_path());
    if (!out.save(QString::fromStdString(dst.string()))) {
      QMessageBox::warning(this, "Save failed", "Failed to save: " + QString::fromStdString(dst.string()));
      return;
    }
  }

  m_lastMasks = std::move(generatedMasks);

  // Update previews
  refreshMaskPreview();
  onPreviewSum();

  emit projectDataChanged();
  emit masksWrittenToDisk();
  emit requestProjectSave();
  refreshGuidance();
#endif
}

QImage BlendMultiProjectorWidget::generateSumPreview(const std::vector<QImage>& masks) const {
  if (masks.empty()) return QImage();
  int W = 0;
  int H = 0;
  for (const auto& m : masks) {
    if (!m.isNull() && m.width() > 0 && m.height() > 0) {
      W = m.width();
      H = m.height();
      break;
    }
  }
  if (W <= 0 || H <= 0) return QImage();

  QImage out(W, H, QImage::Format_Grayscale8);
  out.fill(0);

  for (int y=0; y<H; ++y) {
    uint8_t* o = out.scanLine(y);
    for (int x=0; x<W; ++x) {
      int sum = 0;
      bool hasValid = false;
      for (const auto& m : masks) {
        if (m.isNull() || m.width() != W || m.height() != H) continue;
        sum += (int)m.constScanLine(y)[x];
        hasValid = true;
      }
      if (!hasValid) {
        o[x] = 0;
        continue;
      }
      sum = std::min(255, sum); // ideal is 255, outside union is 0
      o[x] = (uint8_t)sum;
    }
  }
  return out;
}

void BlendMultiProjectorWidget::onPreviewSum() {
  if (m_lastMasks.empty()) {
    m_previewSum->setPixmap(QPixmap());
    if (m_previewSum->text().isEmpty()) {
      m_previewSum->setText("No masks generated yet");
    }
    return;
  }
  QImage sum = generateSumPreview(m_lastMasks);
  if (sum.isNull()) {
    m_previewSum->setPixmap(QPixmap());
    m_previewSum->setText("Sum preview unavailable (masks are incomplete). Generate again.");
    return;
  }
  m_previewSum->setText(QString());
  QPixmap pm = QPixmap::fromImage(sum.scaled(m_previewSum->size(), Qt::KeepAspectRatio));
  m_previewSum->setPixmap(pm);
}

} // namespace calib_ui
