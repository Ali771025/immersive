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
#include <QElapsedTimer>
#include <QImage>
#include <cstdint>
#include <vector>

#include <cir/Types.hpp>
#include <cir/Mesh.hpp>
#include <cir/video/GstVideoSource.hpp>

#if CIR_HAS_OPENCV
  #include <opencv2/core.hpp>
  #include <opencv2/features2d.hpp>
#endif

namespace calib_ui {

// Phase 10: Real-time calibration using feature matching (ORB).
// Capture a reference frame, then track homography and update mesh in real-time.
class RealtimeCalibWidget : public QWidget {
  Q_OBJECT
public:
  explicit RealtimeCalibWidget(QWidget* parent = nullptr);
  ~RealtimeCalibWidget() override;

  void setProject(const cir::Project& project, const std::vector<cir::Mesh>& meshes);
  void updateProjectMetadata(const cir::Project& project, const std::vector<cir::Mesh>& meshes);
  void setMeshes(const std::vector<cir::Mesh>& meshes);
  void setActiveChannelIndex(int idx);

signals:
  void meshSuggested(int channelIndex, const cir::Mesh& mesh);

private slots:
  void onStart();
  void onStop();
  void onSetReference();
  void onToggleTracking();
  void onTick();

private:
  void updatePreviewLabel(const QImage& img);
  void showStatus(const QString& s);
  void updateAdaptiveTelemetry(const QString& phase, double inlierRatio, int inliers, int matches);
  void resetReference(const QString& reason);
#if CIR_HAS_OPENCV
  void ensureFeaturePipeline();
  void updateAdaptiveFeatureBudget(double procMs, bool trackingGood, double inlierRatio);
#endif

  cir::Project m_project{};
  std::vector<cir::Mesh> m_meshes;
  int m_activeIdx = 0;

  // GStreamer
  cir::video::GstVideoSource m_source;
  QTimer* m_timer = nullptr;
  QElapsedTimer m_updateTimer;

  // UI
  QComboBox* m_channelCombo = nullptr;
  QComboBox* m_srcCombo = nullptr;
  QLineEdit* m_uri = nullptr;

  QPushButton* m_btnStart = nullptr;
  QPushButton* m_btnStop = nullptr;
  QPushButton* m_btnReference = nullptr;
  QPushButton* m_btnTrack = nullptr;

  QSpinBox* m_maxFeatures = nullptr;
  QSpinBox* m_minMatches = nullptr;
  QSpinBox* m_updateMs = nullptr;
  QDoubleSpinBox* m_ratio = nullptr;
  QDoubleSpinBox* m_ransac = nullptr;
  QDoubleSpinBox* m_smooth = nullptr;
  QCheckBox* m_autoApply = nullptr;
  QCheckBox* m_inlierOverlay = nullptr;
  QCheckBox* m_adaptiveQuality = nullptr;

  QLabel* m_preview = nullptr;
  QLabel* m_status = nullptr;
  QLabel* m_telemetry = nullptr;

  QImage m_lastFrame;
  uint64_t m_lastFramePtsNs = 0;
  uint64_t m_lastProcessedPtsNs = 0;
  double m_procEmaMs = 0.0;
  int m_trackingFailStreak = 0;
  QElapsedTimer m_telemetryLogTimer;

  bool m_tracking = false;
  bool m_haveReference = false;

  cir::Mesh m_refMesh;

#if CIR_HAS_OPENCV
  cv::Mat m_refGray;
  std::vector<cv::KeyPoint> m_refKeypoints;
  cv::Mat m_refDesc;
  cv::Mat m_lastHomography;
  int m_refWidth = 0;
  int m_refHeight = 0;
  cv::Ptr<cv::ORB> m_orb;
  cv::Ptr<cv::DescriptorMatcher> m_matcher;
  int m_orbFeatureBudget = 0;
  int m_adaptiveFeatureBudget = 0;
#endif
};

} // namespace calib_ui
