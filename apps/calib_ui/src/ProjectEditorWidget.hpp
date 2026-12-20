#pragma once
#include <QWidget>
#include <cir/Types.hpp>

class QLineEdit;
class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;

namespace calib_ui {

class ProjectEditorWidget : public QWidget {
  Q_OBJECT
public:
  explicit ProjectEditorWidget(QWidget* parent = nullptr);

  void setActiveChannel(const cir::Project& p, int index);
  void setProject(const cir::Project& p);
  cir::Project project() const;

signals:
  void projectChanged();

private slots:
  void onAnyChanged();
  void onSurfaceTypeChanged(int idx);

private:
  void rebuildSurfaceForm();

  cir::Project m_project;
  int m_activeChannel = 0;
  int m_settingProjectDepth = 0;

  QLineEdit* m_name = nullptr;
  QComboBox* m_surfaceType = nullptr;

  // content model
  QDoubleSpinBox* m_fovX = nullptr;
  QDoubleSpinBox* m_fovY = nullptr;

  // Surface common
  QDoubleSpinBox* m_radius = nullptr;

  // flat
  QDoubleSpinBox* m_flatW = nullptr;
  QDoubleSpinBox* m_flatH = nullptr;

  // cylinder
  QComboBox* m_curvedAxis = nullptr;
  QDoubleSpinBox* m_arcDeg = nullptr;

  // spherical
  QDoubleSpinBox* m_azDeg = nullptr;
  QDoubleSpinBox* m_elDeg = nullptr;

  // channel
  QSpinBox* m_gridW = nullptr;
  QSpinBox* m_gridH = nullptr;
  QSpinBox* m_outW = nullptr;
  QSpinBox* m_outH = nullptr;

  // blend + black params
  QLineEdit* m_blendPath = nullptr;
  QDoubleSpinBox* m_blendGamma = nullptr;
  QComboBox* m_blendMode = nullptr;
  QDoubleSpinBox* m_mbLowLod = nullptr;
  QDoubleSpinBox* m_mbHighSharpness = nullptr;
  QDoubleSpinBox* m_poissonMix = nullptr;
  QCheckBox* m_contentAdaptiveEnabled = nullptr;
  QComboBox* m_contentAdaptiveMode = nullptr;
  QLineEdit* m_contentAdaptiveMapPath = nullptr;
  QDoubleSpinBox* m_contentAdaptiveStrength = nullptr;

  QLineEdit* m_lut3dPath = nullptr;
  QSpinBox* m_lut3dSize = nullptr;

  QLineEdit* m_blackMaskPath = nullptr;
  QDoubleSpinBox* m_blackLift = nullptr;
  QLineEdit* m_blackMapPath = nullptr;
  QDoubleSpinBox* m_blackGamma = nullptr;
  QDoubleSpinBox* m_blackRolloff = nullptr;

  QWidget* m_surfaceParamsContainer = nullptr;
};

} // namespace calib_ui
