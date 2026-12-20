#pragma once
#include <QWidget>
#include <QComboBox>
#include <QLineEdit>
#include <QSpinBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QPlainTextEdit>
#include <QPushButton>
#include <QProgressBar>
#include <QTimer>
#include <QLabel>
#include <QListWidget>
#include <atomic>
#include <thread>
#include <optional>
#include <filesystem>
#include <vector>

#include <cir/Types.hpp>
#include <cir/Mesh.hpp>
#include <cir/video/GstVideoSource.hpp>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/core.hpp>
#endif

namespace calib_ui {

class PatternWindow;

// Phase 7: Fully automatic calibration using Structured Light (Gray code).
// This widget is designed to be "industrial skeleton": it owns
// - camera capture (GStreamer appsink -> RGBA frames)
// - pattern playback windows per projector/screen
// - decoding + mesh / blend / gain / color outputs
//
// NOTE: The code is written to compile without OpenCV, but the actual
// structured light decoding is available only if OpenCV is present.
class StructuredLightWidget : public QWidget {
  Q_OBJECT
public:
  explicit StructuredLightWidget(QWidget* parent=nullptr);
  ~StructuredLightWidget() override;

  void setProject(const cir::Project& p, const std::vector<cir::Mesh>& meshes);
  void setProjectDir(const std::filesystem::path& dir);

signals:
  void calibrationFinished(const cir::Project& updatedProject, const std::vector<cir::Mesh>& meshes);

private slots:
  void onStartCamera();
  void onStopCamera();
  void onAutoCalibrate();
  void onDriftCheck();
  void onAutoRecalibrate();
  void onCancel();

  void onPreviewTick();

private:
  struct CalibrationRunOptions {
    int settleMs = 150;
    int dropFrames = 2;
    int multiplexMode = 0;
    float minContrast = 0.15f;
    float bitConfidence = 0.08f;
    float gainMin = 0.6f;
    float gainMax = 1.4f;
    int fillMode = 0;
    int inpaintRadius = 3;
    int guidedRadius = 8;
    float guidedEps = 0.001f;
    int jointDiameter = 7;
    float jointSigmaColor = 0.08f;
    float jointSigmaSpace = 4.0f;
    float ransacCoarse = 3.0f;
    float ransacTight = 1.5f;
    float spatialTol = 3.0f;
    int spatialMedian = 3;
    int baselineSize = 64;
    float driftThreshold = 2.0f;
    int dotSpacing = 48;
  };

  struct DriftRunOptions {
    int settleMs = 150;
    int dropFrames = 2;
    int baselineSize = 64;
    float driftThreshold = 2.0f;
    int dotSpacing = 48;
  };

  CalibrationRunOptions captureCalibrationOptions() const;
  DriftRunOptions captureDriftOptions() const;

  void logLine(const QString& s);
  bool ensureCameraRunning();
  std::vector<int> selectedChannelIndices() const;
  void runDriftWorker(std::vector<int> indices,
                      bool autoRecalibrate,
                      DriftRunOptions driftOptions,
                      CalibrationRunOptions recalibOptions);

  // Pattern playback management
  void ensurePatternWindows();
  void closePatternWindows();
  void showPattern(int channelIdx, const QImage& img);
  void showPatterns(const std::vector<QImage>& images);
  void showAllBlack();

#if CIR_CALIB_HAS_OPENCV
  struct Captured {
    cv::Mat rgba;
    cv::Mat gray;
  };
  Captured captureAfterPattern(int channelIdx, const QImage& patternImg, int settleMs, int dropFrames);
  Captured captureAfterPatternSet(const std::vector<QImage>& patternImgs, int settleMs, int dropFrames);
#endif

  // Worker thread body
  void runCalibrationWorker(std::vector<int> indices, CalibrationRunOptions options);

private:
  cir::Project m_project{};
  std::vector<cir::Mesh> m_meshes;
  std::optional<std::filesystem::path> m_projectDir;

  // Camera
  cir::video::GstVideoSource m_cam;

  // UI
  QComboBox* m_srcCombo = nullptr;
  QLineEdit* m_uri = nullptr;
  QLineEdit* m_customPipeline = nullptr;

  QListWidget* m_channelList = nullptr;
  QPushButton* m_btnStart = nullptr;
  QPushButton* m_btnStop = nullptr;
  QPushButton* m_btnAuto = nullptr;
  QPushButton* m_btnDrift = nullptr;
  QPushButton* m_btnAutoRecal = nullptr;
  QPushButton* m_btnCancel = nullptr;

  QSpinBox* m_camW = nullptr;
  QSpinBox* m_camH = nullptr;
  QSpinBox* m_camFps = nullptr;

  QSpinBox* m_settleMs = nullptr;
  QDoubleSpinBox* m_minContrast = nullptr;
  QDoubleSpinBox* m_bitConfidence = nullptr;

  QDoubleSpinBox* m_gainMin = nullptr;
  QDoubleSpinBox* m_gainMax = nullptr;

  QSpinBox* m_dropFrames = nullptr;      // extra frames to drop after pattern change
  QSpinBox* m_baselineSize = nullptr;    // baseline downsample size (e.g., 64)
  QDoubleSpinBox* m_driftThreshold = nullptr;
  QSpinBox* m_dotSpacing = nullptr;
  QComboBox* m_multiplexMode = nullptr;
  QComboBox* m_fillMode = nullptr;
  QSpinBox* m_inpaintRadius = nullptr;
  QSpinBox* m_guidedRadius = nullptr;
  QDoubleSpinBox* m_guidedEps = nullptr;
  QSpinBox* m_jointDiameter = nullptr;
  QDoubleSpinBox* m_jointSigmaColor = nullptr;
  QDoubleSpinBox* m_jointSigmaSpace = nullptr;
  QDoubleSpinBox* m_ransacCoarse = nullptr;
  QDoubleSpinBox* m_ransacTight = nullptr;
  QDoubleSpinBox* m_spatialTol = nullptr;
  QSpinBox* m_spatialMedian = nullptr;

  QProgressBar* m_progress = nullptr;
  QLabel* m_preview = nullptr;
  QPlainTextEdit* m_log = nullptr;
  QTimer* m_previewTimer = nullptr;

  // Pattern windows (per projector/channel)
  std::vector<PatternWindow*> m_windows;

  // Worker state
  std::thread m_worker;
  std::atomic<bool> m_running{false};
  std::atomic<bool> m_cancel{false};
};

} // namespace calib_ui
