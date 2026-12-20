#pragma once
#include <QWidget>
#include <QImage>
#include <QComboBox>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QString>
#include <cir/Types.hpp>

#include "BezierPathEditorWidget.hpp"

namespace calib_ui {

// Phase 5.2+: Multi-projector coverage polygons + combined blend mask generator.
// Generates per-channel masks so weights sum to 1 in overlap regions (industrial soft-edge blend).
class BlendMultiProjectorWidget : public QWidget {
  Q_OBJECT
public:
  explicit BlendMultiProjectorWidget(QWidget* parent = nullptr);

  void setProject(const cir::Project& project);
  // Update output sizes / paths without resetting coverage edits.
  void updateProjectMetadata(const cir::Project& project);
  void applyToProject(cir::Project& project) const;

  void setProjectDir(const QString& dir); // directory containing project.cir.json
  void setActiveChannelIndex(int idx);

signals:
  void projectDataChanged();     // coverage/settings changed
  void masksWrittenToDisk();     // after successful export
  void requestProjectSave();     // ask main window to persist project metadata/json

private slots:
  void onChannelChanged(int idx);
  void onInitRect();
  void onClear();
  void onAutoSmooth();
  void onGenerateMasks();
  void onPreviewSum();

private:
  struct ChannelUiState {
    cir::CoverageShape coverage;
    cir::BlendGenerator gen;
    cir::BlendInfo blend; // for path+gamma (runtime)
  };

  void syncUiFromChannel(int idx);
  void syncChannelFromUi(int idx);
  void refreshMaskPreview();
  void refreshGuidance();
  QString nextActionText() const;
  bool canGenerateMasks(QString* reason = nullptr) const;
  void invalidateGeneratedMasks(const QString& reason);

  // mask generation helpers
  QImage rasterizeCoverageMask(const cir::CoverageShape& cov, int w, int h) const;
  QImage generateSumPreview(const std::vector<QImage>& masks) const;

  QString m_projectDir;
  cir::Project m_project; // copy for local editing
  std::vector<ChannelUiState> m_state;

  int m_activeIdx = 0;

  QComboBox* m_channelCombo = nullptr;
  QCheckBox* m_covEnabled = nullptr;
  QSpinBox* m_rampPx = nullptr;
  QComboBox* m_curveCombo = nullptr;
  QDoubleSpinBox* m_priority = nullptr;

  QPushButton* m_btnInitRect = nullptr;
  QPushButton* m_btnClear = nullptr;
  QPushButton* m_btnAutoSmooth = nullptr;
  QPushButton* m_btnGenerate = nullptr;
  QPushButton* m_btnPreviewSum = nullptr;

  BezierPathEditorWidget* m_editor = nullptr;

  QLabel* m_previewMask = nullptr;
  QLabel* m_previewSum = nullptr;
  QLabel* m_nextAction = nullptr;

  // last generated (per channel)
  std::vector<QImage> m_lastMasks;
  bool m_syncingUi = false;
};

} // namespace calib_ui
