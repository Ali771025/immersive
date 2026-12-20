#include "ProjectEditorWidget.hpp"
#include <algorithm>

#include <QGridLayout>
#include <QVBoxLayout>
#include <QLineEdit>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QSpinBox>
#include <QGroupBox>
#include <QLabel>
#include <QCheckBox>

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

namespace {
constexpr int kGroupGap = 10;
constexpr int kGridHMargin = 8;
constexpr int kGridVMargin = 4;
constexpr int kGridHSpacing = 8;
constexpr int kGridVSpacing = 4;
} // namespace

static void configureGrid(QGridLayout* grid) {
  grid->setContentsMargins(kGridHMargin, kGridVMargin, kGridHMargin, kGridVMargin);
  grid->setHorizontalSpacing(kGridHSpacing);
  grid->setVerticalSpacing(kGridVSpacing);
  grid->setColumnStretch(1, 1);
}

static QLabel* makeFormLabel(const QString& text, QWidget* parent) {
  auto* label = new QLabel(text, parent);
  label->setAlignment(Qt::AlignRight | Qt::AlignVCenter);
  return label;
}

ProjectEditorWidget::ProjectEditorWidget(QWidget* parent) : QWidget(parent) {
  auto* root = new QGridLayout(this);
  root->setHorizontalSpacing(kGroupGap);
  root->setVerticalSpacing(kGroupGap);
  root->setContentsMargins(16, 12, 16, 12);
  root->setAlignment(Qt::AlignTop | Qt::AlignLeft);
  root->setColumnStretch(0, 1);
  root->setColumnStretch(1, 1);

  auto* leftColumn = new QWidget(this);
  auto* leftLayout = new QVBoxLayout(leftColumn);
  leftLayout->setSpacing(kGroupGap);
  leftLayout->setContentsMargins(0, 0, 0, 0);

  auto* rightColumn = new QWidget(this);
  auto* rightLayout = new QVBoxLayout(rightColumn);
  rightLayout->setSpacing(kGroupGap);
  rightLayout->setContentsMargins(0, 0, 0, 0);

  auto addLeft = [&](QGroupBox* box) { leftLayout->addWidget(box); };
  auto addRight = [&](QGroupBox* box) { rightLayout->addWidget(box); };

  auto* gbProject = new QGroupBox("Project", this);
  auto* gridProject = new QGridLayout(gbProject);
  configureGrid(gridProject);
  int projectRow = 0;
  m_name = new QLineEdit(this);
  gridProject->addWidget(makeFormLabel("Name", gbProject), projectRow, 0);
  gridProject->addWidget(m_name, projectRow, 1);
  ++projectRow;
  addLeft(gbProject);

  auto* gbContent = new QGroupBox("Content Model (starter mesh generation)", this);
  auto* gridContent = new QGridLayout(gbContent);
  configureGrid(gridContent);
  int contentRow = 0;
  m_fovX = makeDouble(1.0, 220.0, 1.0, 1);
  m_fovY = makeDouble(1.0, 180.0, 1.0, 1);
  gridContent->addWidget(makeFormLabel("FOV X (deg)", gbContent), contentRow, 0);
  gridContent->addWidget(m_fovX, contentRow, 1);
  ++contentRow;
  gridContent->addWidget(makeFormLabel("FOV Y (deg)", gbContent), contentRow, 0);
  gridContent->addWidget(m_fovY, contentRow, 1);
  ++contentRow;
  addLeft(gbContent);

  auto* gbSurface = new QGroupBox("Surface", this);
  auto* gridSurface = new QGridLayout(gbSurface);
  configureGrid(gridSurface);
  int surfaceRow = 0;

  auto* typeLabel = makeFormLabel("Type", gbSurface);
  m_surfaceType = new QComboBox(this);
  m_surfaceType->addItem("flat");
  m_surfaceType->addItem("cylinder");
  m_surfaceType->addItem("spherical");
  m_surfaceType->addItem("dome");
  gridSurface->addWidget(typeLabel, surfaceRow, 0);
  gridSurface->addWidget(m_surfaceType, surfaceRow, 1);
  ++surfaceRow;

  m_surfaceParamsContainer = new QWidget(this);
  gridSurface->addWidget(m_surfaceParamsContainer, surfaceRow, 0, 1, 2);
  addLeft(gbSurface);

  auto* gbChannel = new QGroupBox("Output and Mesh (Active Channel)", this);
  auto* gridCh = new QGridLayout(gbChannel);
  configureGrid(gridCh);
  int chRow = 0;
  m_outW = makeInt(320, 8192, 16);
  m_outH = makeInt(240, 8192, 16);
  m_gridW = makeInt(2, 512, 1);
  m_gridH = makeInt(2, 512, 1);
  m_outW->setObjectName("OutputWidth");
  m_outW->setAccessibleName("Output width");
  gridCh->addWidget(makeFormLabel("Output Width", gbChannel), chRow, 0);
  gridCh->addWidget(m_outW, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Output Height", gbChannel), chRow, 0);
  gridCh->addWidget(m_outH, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Mesh Grid W", gbChannel), chRow, 0);
  gridCh->addWidget(m_gridW, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Mesh Grid H", gbChannel), chRow, 0);
  gridCh->addWidget(m_gridH, chRow, 1);
  ++chRow;

  addRight(gbChannel);
  gbChannel = new QGroupBox("Edge Blend (Shared Tuning)", this);
  gridCh = new QGridLayout(gbChannel);
  configureGrid(gridCh);
  chRow = 0;

  m_blendPath = new QLineEdit(this);
  m_blendGamma = makeDouble(0.1, 5.0, 0.1, 2);
  m_blendMode = new QComboBox(this);
  m_blendMode->addItems({"simple", "multiband", "poisson"});
  m_mbLowLod = makeDouble(0.0, 8.0, 0.1, 2);
  m_mbHighSharpness = makeDouble(0.1, 16.0, 0.1, 2);
  m_poissonMix = makeDouble(0.0, 1.0, 0.01, 2);
  m_mbLowLod->setValue(1.5);
  m_mbHighSharpness->setValue(2.0);
  m_poissonMix->setValue(0.0);
  gridCh->addWidget(makeFormLabel("Blend Mask Path (rel)", gbChannel), chRow, 0);
  gridCh->addWidget(m_blendPath, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Blend Gamma", gbChannel), chRow, 0);
  gridCh->addWidget(m_blendGamma, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Blend Mode", gbChannel), chRow, 0);
  gridCh->addWidget(m_blendMode, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("MB Low LOD", gbChannel), chRow, 0);
  gridCh->addWidget(m_mbLowLod, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("MB High Sharpness", gbChannel), chRow, 0);
  gridCh->addWidget(m_mbHighSharpness, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Poisson Mix", gbChannel), chRow, 0);
  gridCh->addWidget(m_poissonMix, chRow, 1);
  ++chRow;

  addRight(gbChannel);
  gbChannel = new QGroupBox("Content-Adaptive Blend", this);
  gridCh = new QGridLayout(gbChannel);
  configureGrid(gridCh);
  chRow = 0;

  m_contentAdaptiveEnabled = new QCheckBox("Enable content-adaptive weights", this);
  m_contentAdaptiveMode = new QComboBox(this);
  m_contentAdaptiveMode->addItems({"contrast", "edges", "confidence"});
  m_contentAdaptiveMode->setEditable(true);
  m_contentAdaptiveMapPath = new QLineEdit(this);
  m_contentAdaptiveStrength = makeDouble(0.0, 8.0, 0.1, 2);
  gridCh->addWidget(makeFormLabel("Content-Adaptive", gbChannel), chRow, 0);
  gridCh->addWidget(m_contentAdaptiveEnabled, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("CA Mode", gbChannel), chRow, 0);
  gridCh->addWidget(m_contentAdaptiveMode, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("CA Map Path (rel)", gbChannel), chRow, 0);
  gridCh->addWidget(m_contentAdaptiveMapPath, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("CA Strength", gbChannel), chRow, 0);
  gridCh->addWidget(m_contentAdaptiveStrength, chRow, 1);
  ++chRow;

  addRight(gbChannel);
  gbChannel = new QGroupBox("Color and Black Level", this);
  gridCh = new QGridLayout(gbChannel);
  configureGrid(gridCh);
  chRow = 0;

  m_lut3dPath = new QLineEdit(this);
  m_lut3dSize = makeInt(2, 256, 1);
  gridCh->addWidget(makeFormLabel("3D LUT Path (rel)", gbChannel), chRow, 0);
  gridCh->addWidget(m_lut3dPath, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("3D LUT Size", gbChannel), chRow, 0);
  gridCh->addWidget(m_lut3dSize, chRow, 1);
  ++chRow;

  m_blackMaskPath = new QLineEdit(this);
  m_blackLift = makeDouble(0.0, 0.30, 0.005, 3);
  gridCh->addWidget(makeFormLabel("Black Mask Path (rel)", gbChannel), chRow, 0);
  gridCh->addWidget(m_blackMaskPath, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Black Lift", gbChannel), chRow, 0);
  gridCh->addWidget(m_blackLift, chRow, 1);
  ++chRow;
  m_blackMapPath = new QLineEdit(this);
  m_blackGamma = makeDouble(0.1, 5.0, 0.05, 2);
  m_blackRolloff = makeDouble(0.0, 2.0, 0.05, 2);
  gridCh->addWidget(makeFormLabel("Black Map Path (rel)", gbChannel), chRow, 0);
  gridCh->addWidget(m_blackMapPath, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Black Gamma", gbChannel), chRow, 0);
  gridCh->addWidget(m_blackGamma, chRow, 1);
  ++chRow;
  gridCh->addWidget(makeFormLabel("Black Rolloff", gbChannel), chRow, 0);
  gridCh->addWidget(m_blackRolloff, chRow, 1);
  ++chRow;

  addRight(gbChannel);

  leftLayout->addStretch(1);
  rightLayout->addStretch(1);
  root->addWidget(leftColumn, 0, 0);
  root->addWidget(rightColumn, 0, 1);

  connect(m_name, &QLineEdit::textEdited, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_fovX, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_fovY, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_surfaceType, qOverload<int>(&QComboBox::currentIndexChanged), this, &ProjectEditorWidget::onSurfaceTypeChanged);

  connect(m_outW, qOverload<int>(&QSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_outH, qOverload<int>(&QSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_gridW, qOverload<int>(&QSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_gridH, qOverload<int>(&QSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);

  connect(m_blendPath, &QLineEdit::textEdited, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blendGamma, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blendMode, qOverload<int>(&QComboBox::currentIndexChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_mbLowLod, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_mbHighSharpness, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_poissonMix, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_contentAdaptiveEnabled, &QCheckBox::toggled, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_contentAdaptiveMode, &QComboBox::editTextChanged, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_contentAdaptiveMapPath, &QLineEdit::textEdited, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_contentAdaptiveStrength, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_lut3dPath, &QLineEdit::textEdited, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_lut3dSize, qOverload<int>(&QSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blackMaskPath, &QLineEdit::textEdited, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blackLift, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blackMapPath, &QLineEdit::textEdited, this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blackGamma, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  connect(m_blackRolloff, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);

  rebuildSurfaceForm();
}

void ProjectEditorWidget::rebuildSurfaceForm() {
  if (auto* oldLayout = m_surfaceParamsContainer->layout()) {
    delete oldLayout;
  }
  const auto children =
      m_surfaceParamsContainer->findChildren<QWidget*>(QString(), Qt::FindDirectChildrenOnly);
  for (auto* child : children) {
    delete child;
  }
  m_radius = nullptr;
  m_flatW = nullptr;
  m_flatH = nullptr;
  m_curvedAxis = nullptr;
  m_arcDeg = nullptr;
  m_azDeg = nullptr;
  m_elDeg = nullptr;
  auto* grid = new QGridLayout(m_surfaceParamsContainer);
  grid->setContentsMargins(0, 0, 0, 0);
  grid->setHorizontalSpacing(kGridHSpacing);
  grid->setVerticalSpacing(kGridVSpacing);
  grid->setColumnStretch(1, 1);
  int row = 0;

  m_radius = makeDouble(0.1, 200.0, 0.1, 3);
  grid->addWidget(makeFormLabel("Radius (m)", m_surfaceParamsContainer), row, 0);
  grid->addWidget(m_radius, row, 1);
  ++row;
  connect(m_radius, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);

  const auto type = cir::SurfaceTypeFromString(m_surfaceType->currentText().toStdString());
  if (type == cir::SurfaceType::Flat) {
    m_flatW = makeDouble(0.1, 100.0, 0.1, 3);
    m_flatH = makeDouble(0.1, 100.0, 0.1, 3);
    grid->addWidget(makeFormLabel("Width (m)", m_surfaceParamsContainer), row, 0);
    grid->addWidget(m_flatW, row, 1);
    ++row;
    grid->addWidget(makeFormLabel("Height (m)", m_surfaceParamsContainer), row, 0);
    grid->addWidget(m_flatH, row, 1);
    ++row;
    connect(m_flatW, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
    connect(m_flatH, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  } else if (type == cir::SurfaceType::Cylinder) {
    m_curvedAxis = new QComboBox(this);
    m_curvedAxis->addItems({"horizontal", "vertical"});
    grid->addWidget(makeFormLabel("Curved Axis", m_surfaceParamsContainer), row, 0);
    grid->addWidget(m_curvedAxis, row, 1);
    ++row;
    connect(m_curvedAxis, qOverload<int>(&QComboBox::currentIndexChanged), this, &ProjectEditorWidget::onAnyChanged);
    m_arcDeg = makeDouble(1.0, 220.0, 1.0, 1);
    grid->addWidget(makeFormLabel("Arc (deg)", m_surfaceParamsContainer), row, 0);
    grid->addWidget(m_arcDeg, row, 1);
    ++row;
    connect(m_arcDeg, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  } else if (type == cir::SurfaceType::Spherical || type == cir::SurfaceType::Dome) {
    m_azDeg = makeDouble(1.0, 220.0, 1.0, 1);
    m_elDeg = makeDouble(1.0, 180.0, 1.0, 1);
    grid->addWidget(makeFormLabel("Azimuth (deg)", m_surfaceParamsContainer), row, 0);
    grid->addWidget(m_azDeg, row, 1);
    ++row;
    grid->addWidget(makeFormLabel("Elevation (deg)", m_surfaceParamsContainer), row, 0);
    grid->addWidget(m_elDeg, row, 1);
    ++row;
    connect(m_azDeg, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
    connect(m_elDeg, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &ProjectEditorWidget::onAnyChanged);
  }

  setProject(m_project);
}

void ProjectEditorWidget::setActiveChannel(const cir::Project& p, int index) {
  m_activeChannel = index;
  setProject(p);
}

void ProjectEditorWidget::setProject(const cir::Project& p) {
  struct ProjectUpdateGuard {
    int& depth;
    explicit ProjectUpdateGuard(int& d) : depth(d) { ++depth; }
    ~ProjectUpdateGuard() { --depth; }
  };

  ProjectUpdateGuard guard(m_settingProjectDepth);
  m_project = p;
  m_activeChannel = std::clamp(m_activeChannel, 0, std::max(0, static_cast<int>(p.channels.size()) - 1));

  m_name->setText(QString::fromStdString(m_project.project_name));
  m_fovX->setValue(m_project.content.fov_x_deg);
  m_fovY->setValue(m_project.content.fov_y_deg);

  const QString st = QString::fromStdString(cir::ToString(m_project.surface.type));
  int idx = m_surfaceType->findText(st);
  if (idx < 0) idx = 0;
  if (m_surfaceType->currentIndex() != idx) {
    m_surfaceType->setCurrentIndex(idx);
    return;
  }

  if (m_radius) m_radius->setValue(m_project.surface.radius_m);

  if (m_project.surface.type == cir::SurfaceType::Flat) {
    if (m_flatW) m_flatW->setValue(m_project.surface.width_m);
    if (m_flatH) m_flatH->setValue(m_project.surface.height_m);
  } else if (m_project.surface.type == cir::SurfaceType::Cylinder) {
    if (m_curvedAxis) {
      const QString axis = QString::fromStdString(m_project.surface.curved_axis);
      int axisIdx = m_curvedAxis->findText(axis);
      if (axisIdx >= 0) {
        m_curvedAxis->setCurrentIndex(axisIdx);
      } else {
        m_curvedAxis->setCurrentIndex(0);
      }
    }
    if (m_arcDeg) m_arcDeg->setValue(m_project.surface.arc_deg);
  } else if (m_project.surface.type == cir::SurfaceType::Spherical ||
             m_project.surface.type == cir::SurfaceType::Dome) {
    if (m_azDeg) m_azDeg->setValue(m_project.surface.azimuth_deg);
    if (m_elDeg) m_elDeg->setValue(m_project.surface.elevation_deg);
  }

  if (!m_project.channels.empty()) {
    const auto& ch = m_project.channels[m_activeChannel];
    m_outW->setValue(ch.output.width);
    m_outH->setValue(ch.output.height);
    m_gridW->setValue(ch.mesh.grid_w);
    m_gridH->setValue(ch.mesh.grid_h);
    m_blendPath->setText(QString::fromStdString(ch.blend.path));
    m_blendGamma->setValue(ch.blend.gamma);
    const QString blendMode = QString::fromStdString(ch.blend.mode.empty() ? "simple" : ch.blend.mode);
    int blendModeIdx = m_blendMode->findText(blendMode);
    if (blendModeIdx < 0) blendModeIdx = 0;
    m_blendMode->setCurrentIndex(blendModeIdx);
    m_mbLowLod->setValue(ch.blend.mb_low_lod);
    m_mbHighSharpness->setValue(ch.blend.mb_high_sharpness);
    m_poissonMix->setValue(ch.blend.poisson_mix);
    m_contentAdaptiveEnabled->setChecked(ch.blend.adaptive.enabled);
    const QString caMode = QString::fromStdString(ch.blend.adaptive.mode);
    int caIdx = m_contentAdaptiveMode->findText(caMode);
    if (caIdx >= 0) {
      m_contentAdaptiveMode->setCurrentIndex(caIdx);
    } else {
      m_contentAdaptiveMode->setEditText(caMode);
    }
    const QString chId = QString::fromStdString(ch.id.empty() ? "P0" : ch.id);
    m_contentAdaptiveMapPath->setPlaceholderText(QString("channels/%1/content_adaptive.png").arg(chId));
    m_contentAdaptiveMapPath->setText(QString::fromStdString(ch.blend.adaptive.map_path));
    m_contentAdaptiveStrength->setValue(ch.blend.adaptive.strength);

    m_lut3dPath->setPlaceholderText(QString("channels/%1/color_lut.cube").arg(chId));
    m_lut3dPath->setText(QString::fromStdString(ch.color.lut3d_path));
    m_lut3dSize->setValue(ch.color.lut3d_size);

    m_blackMaskPath->setText(QString::fromStdString(ch.black.mask_path));
    m_blackLift->setValue(ch.black.lift);
    m_blackMapPath->setPlaceholderText(QString("channels/%1/black_level_map.png").arg(chId));
    m_blackMapPath->setText(QString::fromStdString(ch.black.map_path));
    m_blackGamma->setValue(ch.black.gamma);
    m_blackRolloff->setValue(ch.black.rolloff);
  }
}

cir::Project ProjectEditorWidget::project() const {
  cir::Project p = m_project;
  p.project_name = m_name->text().toStdString();
  p.content.mapping = "perspective_to_surface";
  p.content.fov_x_deg = m_fovX->value();
  p.content.fov_y_deg = m_fovY->value();

  p.surface.type = cir::SurfaceTypeFromString(m_surfaceType->currentText().toStdString());
  if (m_radius) p.surface.radius_m = m_radius->value();

  if (p.surface.type == cir::SurfaceType::Flat) {
    if (m_flatW) p.surface.width_m = m_flatW->value();
    if (m_flatH) p.surface.height_m = m_flatH->value();
  } else if (p.surface.type == cir::SurfaceType::Cylinder) {
    if (m_curvedAxis) p.surface.curved_axis = m_curvedAxis->currentText().toStdString();
    if (m_arcDeg) p.surface.arc_deg = m_arcDeg->value();
  } else if (p.surface.type == cir::SurfaceType::Spherical ||
             p.surface.type == cir::SurfaceType::Dome) {
    if (m_azDeg) p.surface.azimuth_deg = m_azDeg->value();
    if (m_elDeg) p.surface.elevation_deg = m_elDeg->value();
  }

  if (p.channels.empty()) {
    cir::Channel ch;
    ch.id = "P0";
    ch.mesh.grid_w = 32;
    ch.mesh.grid_h = 18;
    ch.mesh.path = "channels/P0/warp_mesh.bin";
    ch.blend.path = "channels/P0/blend_mask.png";
    ch.blend.gamma = 1.0f;
    ch.blend.mode = "multiband";
    ch.blend.mb_low_lod = 1.5f;
    ch.blend.mb_high_sharpness = 2.0f;
    ch.blend.poisson_mix = 0.0f;
    ch.blend.adaptive.enabled = false;
    ch.blend.adaptive.mode = "contrast";
    ch.blend.adaptive.map_path = "channels/P0/content_adaptive.png";
    ch.blend.adaptive.strength = 1.0f;
    ch.color.lut3d_path = "channels/P0/color_lut.cube";
    ch.color.lut3d_size = 33;
    ch.black.map_path = "channels/P0/black_level_map.png";
    ch.black.gamma = 1.0f;
    ch.black.rolloff = 0.0f;
    p.channels = { ch };
  }

  auto& activeChannel = p.channels[m_activeChannel];
  const auto channelPath = "channels/" + activeChannel.id + "/";
  activeChannel.output.width = m_outW->value();
  activeChannel.output.height = m_outH->value();
  activeChannel.mesh.grid_w = m_gridW->value();
  activeChannel.mesh.grid_h = m_gridH->value();
  if (activeChannel.mesh.path.empty()) activeChannel.mesh.path = channelPath + "warp_mesh.bin";

  activeChannel.blend.path = m_blendPath->text().toStdString();
  if (activeChannel.blend.path.empty()) activeChannel.blend.path = channelPath + "blend_mask.png";
  const float blendGamma = (float)m_blendGamma->value();
  const std::string blendMode = m_blendMode->currentText().toStdString();
  const float mbLowLod = (float)m_mbLowLod->value();
  const float mbHighSharpness = (float)m_mbHighSharpness->value();
  const float poissonMix = (float)m_poissonMix->value();
  activeChannel.blend.gamma = blendGamma;
  activeChannel.blend.mode = blendMode;
  activeChannel.blend.mb_low_lod = mbLowLod;
  activeChannel.blend.mb_high_sharpness = mbHighSharpness;
  activeChannel.blend.poisson_mix = poissonMix;
  activeChannel.blend.adaptive.enabled = m_contentAdaptiveEnabled->isChecked();
  activeChannel.blend.adaptive.mode = m_contentAdaptiveMode->currentText().toStdString();
  activeChannel.blend.adaptive.map_path = m_contentAdaptiveMapPath->text().toStdString();
  activeChannel.blend.adaptive.strength = (float)m_contentAdaptiveStrength->value();

  activeChannel.color.lut3d_path = m_lut3dPath->text().toStdString();
  activeChannel.color.lut3d_size = m_lut3dSize->value();
  activeChannel.black.mask_path = m_blackMaskPath->text().toStdString();
  activeChannel.black.lift = (float)m_blackLift->value();
  activeChannel.black.map_path = m_blackMapPath->text().toStdString();
  activeChannel.black.gamma = (float)m_blackGamma->value();
  activeChannel.black.rolloff = (float)m_blackRolloff->value();

  // Apply blend tuning defaults to all channels for consistent multi-projector setup.
  for (size_t i = 0; i < p.channels.size(); ++i) {
    auto& ch = p.channels[i];
    ch.blend.gamma = blendGamma;
    ch.blend.mode = blendMode;
    ch.blend.mb_low_lod = mbLowLod;
    ch.blend.mb_high_sharpness = mbHighSharpness;
    ch.blend.poisson_mix = poissonMix;
  }

  return p;
}

void ProjectEditorWidget::onAnyChanged() {
  if (m_settingProjectDepth == 0) emit projectChanged();
}

void ProjectEditorWidget::onSurfaceTypeChanged(int) {
  const bool isSettingProject = (m_settingProjectDepth > 0);
  if (!isSettingProject) {
    // Capture current UI values before rebuilding the surface form.
    m_project = project();
  }
  rebuildSurfaceForm();
  if (!isSettingProject) {
    emit projectChanged();
  }
}

} // namespace calib_ui
