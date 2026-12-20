#pragma once
#include <QWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QTimer>

#include <cir/Types.hpp>
#include <cir/Mesh.hpp>
#include <cir/video/GstVideoSource.hpp>

namespace calib_ui {

// Phase 6: Semi-auto calibration assistant.
// - Show projector pattern (you do it from runtime)
// - Capture camera frames (CSI/USB/RTSP) via GStreamer
// - Detect checkerboard corners (OpenCV)
// - RANSAC homography with user-selected number of correspondences
// - Suggest initial mesh (UVs) that user can refine manually
class AutoAssistWidget : public QWidget {
  Q_OBJECT
public:
  explicit AutoAssistWidget(QWidget* parent = nullptr);
  ~AutoAssistWidget() override;

  void setProject(const cir::Project& project);
  void updateProjectMetadata(const cir::Project& project);
  void setActiveChannelIndex(int idx);

signals:
  void meshSuggested(int channelIndex, const cir::Mesh& mesh);

private slots:
  void onStart();
  void onStop();
  void onCapture();
  void onDetectAndSuggest();

  void onTick();

private:
  void updatePreviewLabel(const QImage& img);
  void showStatus(const QString& s);
  void refreshUiState();
  bool canDetect() const;

  bool buildSuggestedMesh(const QImage& captured, int gridW, int gridH,
                          int boardCols, int boardRows,
                          int K, double ransacThreshPx, bool refineSubpix,
                          cir::Mesh& outMesh);

  cir::Project m_project;
  int m_activeIdx = 0;

  // GStreamer
  cir::video::GstVideoSource m_source;
  QTimer* m_timer = nullptr;

  // UI
  QComboBox* m_channelCombo = nullptr;
  QComboBox* m_srcCombo = nullptr;
  QLineEdit* m_uri = nullptr;

  QPushButton* m_btnStart = nullptr;
  QPushButton* m_btnStop = nullptr;
  QPushButton* m_btnCapture = nullptr;
  QPushButton* m_btnDetect = nullptr;

  QLabel* m_preview = nullptr;
  QLabel* m_status = nullptr;

  QSpinBox* m_boardCols = nullptr;
  QSpinBox* m_boardRows = nullptr;
  QSpinBox* m_numCorr = nullptr;
  QDoubleSpinBox* m_ransac = nullptr;
  QCheckBox* m_refine = nullptr;

  QImage m_lastFrame;
  QImage m_captured;
};

} // namespace calib_ui
