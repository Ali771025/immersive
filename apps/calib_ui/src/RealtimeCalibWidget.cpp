#include "RealtimeCalibWidget.hpp"

#include <cir/MeshGenerator.hpp>
#include <cir/video/PipelineBuilder.hpp>

#include <algorithm>
#include <cmath>

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QMessageBox>
#include <QPixmap>
#include <QDebug>

#if CIR_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
  #include <opencv2/calib3d.hpp>
  #include <opencv2/features2d.hpp>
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

#if CIR_HAS_OPENCV
static cv::Mat qimageToGray(const QImage& img) {
  QImage rgba = img.convertToFormat(QImage::Format_RGBA8888);
  cv::Mat m(rgba.height(), rgba.width(), CV_8UC4, (void*)rgba.bits(), rgba.bytesPerLine());
  cv::Mat gray;
  cv::cvtColor(m, gray, cv::COLOR_RGBA2GRAY);
  return gray.clone();
}

static QImage matToQImageRgb(const cv::Mat& bgr) {
  cv::Mat rgb;
  cv::cvtColor(bgr, rgb, cv::COLOR_BGR2RGB);
  QImage img(rgb.data, rgb.cols, rgb.rows, rgb.step, QImage::Format_RGB888);
  return img.copy();
}

static cv::Mat normalizeHomography(const cv::Mat& H) {
  if (H.empty()) return H;
  cv::Mat out = H.clone();
  double d = out.at<double>(2, 2);
  if (std::abs(d) < 1e-9) d = 1.0;
  out /= d;
  return out;
}
#endif

RealtimeCalibWidget::RealtimeCalibWidget(QWidget* parent)
  : QWidget(parent) {
  auto* root = new QHBoxLayout(this);

  // left controls
  auto* left = new QVBoxLayout();
  auto* box = new QGroupBox("Real-time Feature Match (Phase 10)");
  auto* grid = new QGridLayout(box);
  configureGrid(grid);
  int row = 0;

  m_channelCombo = new QComboBox();
  grid->addWidget(makeFormLabel("Channel", box), row, 0);
  grid->addWidget(m_channelCombo, row, 1);
  ++row;

  m_srcCombo = new QComboBox();
  m_srcCombo->addItems({"CSI (nvarguscamerasrc)", "USB (v4l2src)", "RTSP (uridecodebin)", "Custom pipeline"});
  grid->addWidget(makeFormLabel("Source", box), row, 0);
  grid->addWidget(m_srcCombo, row, 1);
  ++row;

  m_uri = new QLineEdit("/dev/video0");
  grid->addWidget(makeFormLabel("URI/device/pipeline", box), row, 0);
  grid->addWidget(m_uri, row, 1);
  ++row;

  m_btnStart = new QPushButton("Start Camera");
  m_btnStop = new QPushButton("Stop Camera");
  m_btnStop->setEnabled(false);

  auto* captureRow = new QWidget(box);
  auto* captureLayout = new QHBoxLayout(captureRow);
  captureLayout->setContentsMargins(0, 0, 0, 0);
  captureLayout->setSpacing(6);
  captureLayout->addWidget(m_btnStart);
  captureLayout->addWidget(m_btnStop);
  grid->addWidget(makeFormLabel("Capture", box), row, 0);
  grid->addWidget(captureRow, row, 1);
  ++row;

  m_btnReference = new QPushButton("Set Reference Frame");
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnReference, row, 1);
  ++row;

  m_btnTrack = new QPushButton("Start Tracking");
  m_btnTrack->setCheckable(true);
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnTrack, row, 1);
  ++row;

  m_maxFeatures = new QSpinBox();
  m_maxFeatures->setRange(100, 5000);
  m_maxFeatures->setValue(800);
  grid->addWidget(makeFormLabel("Max features", box), row, 0);
  grid->addWidget(m_maxFeatures, row, 1);
  ++row;

  m_minMatches = new QSpinBox();
  m_minMatches->setRange(6, 200);
  m_minMatches->setValue(20);
  grid->addWidget(makeFormLabel("Min matches", box), row, 0);
  grid->addWidget(m_minMatches, row, 1);
  ++row;

  m_ratio = new QDoubleSpinBox();
  m_ratio->setRange(0.5, 0.95);
  m_ratio->setValue(0.75);
  m_ratio->setSingleStep(0.05);
  grid->addWidget(makeFormLabel("Match ratio", box), row, 0);
  grid->addWidget(m_ratio, row, 1);
  ++row;

  m_ransac = new QDoubleSpinBox();
  m_ransac->setRange(0.5, 10.0);
  m_ransac->setValue(3.0);
  m_ransac->setSingleStep(0.5);
  grid->addWidget(makeFormLabel("RANSAC thresh (px)", box), row, 0);
  grid->addWidget(m_ransac, row, 1);
  ++row;

  m_smooth = new QDoubleSpinBox();
  m_smooth->setRange(0.0, 0.95);
  m_smooth->setValue(0.2);
  m_smooth->setSingleStep(0.05);
  grid->addWidget(makeFormLabel("Smoothing (0..1)", box), row, 0);
  grid->addWidget(m_smooth, row, 1);
  ++row;

  m_updateMs = new QSpinBox();
  m_updateMs->setRange(16, 1000);
  m_updateMs->setValue(100);
  grid->addWidget(makeFormLabel("Update interval (ms)", box), row, 0);
  grid->addWidget(m_updateMs, row, 1);
  ++row;

  m_autoApply = new QCheckBox("Auto-apply mesh updates");
  m_autoApply->setChecked(true);
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_autoApply, row, 1);
  ++row;

  m_inlierOverlay = new QCheckBox("Preview inlier-only overlay");
  m_inlierOverlay->setChecked(true);
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_inlierOverlay, row, 1);
  ++row;

  m_adaptiveQuality = new QCheckBox("Adaptive quality (auto features)");
  m_adaptiveQuality->setChecked(true);
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_adaptiveQuality, row, 1);
  ++row;

#if !CIR_HAS_OPENCV
  auto* warn = new QLabel("OpenCV not found at build time.\nFeature matching requires OpenCV.");
  warn->setWordWrap(true);
  warn->setStyleSheet("color: orange;");
  grid->addWidget(makeFormLabel("Warning", box), row, 0);
  grid->addWidget(warn, row, 1);
  ++row;
  m_btnReference->setEnabled(false);
  m_btnTrack->setEnabled(false);
#endif

  left->addWidget(box);
  left->addStretch(1);

  // right preview
  auto* right = new QVBoxLayout();
  m_preview = new QLabel();
  m_preview->setMinimumSize(640, 360);
  m_preview->setAlignment(Qt::AlignCenter);
  m_preview->setStyleSheet("background: #111; border: 1px solid #333;");
  right->addWidget(m_preview, 1);

  m_status = new QLabel("Status: idle");
  m_status->setWordWrap(true);
  right->addWidget(m_status);

  m_telemetry = new QLabel("Adaptive: idle");
  m_telemetry->setWordWrap(true);
  m_telemetry->setStyleSheet("color: #b8c7d1;");
  right->addWidget(m_telemetry);

  root->addLayout(left, 0);
  root->addLayout(right, 1);

  m_timer = new QTimer(this);
  m_timer->setInterval(30);

  connect(m_btnStart, &QPushButton::clicked, this, &RealtimeCalibWidget::onStart);
  connect(m_btnStop, &QPushButton::clicked, this, &RealtimeCalibWidget::onStop);
  connect(m_btnReference, &QPushButton::clicked, this, &RealtimeCalibWidget::onSetReference);
  connect(m_btnTrack, &QPushButton::clicked, this, &RealtimeCalibWidget::onToggleTracking);
  connect(m_timer, &QTimer::timeout, this, &RealtimeCalibWidget::onTick);

  connect(m_channelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, [this](int idx){ m_activeIdx = idx; resetReference("channel changed"); });

  updateAdaptiveTelemetry("idle", -1.0, 0, 0);
}

RealtimeCalibWidget::~RealtimeCalibWidget() {
  onStop();
}

#if CIR_HAS_OPENCV
void RealtimeCalibWidget::ensureFeaturePipeline() {
  const int manualMax = m_maxFeatures ? m_maxFeatures->value() : 800;
  if (m_adaptiveFeatureBudget <= 0) {
    m_adaptiveFeatureBudget = manualMax;
  }
  if (!m_adaptiveQuality || !m_adaptiveQuality->isChecked()) {
    m_adaptiveFeatureBudget = manualMax;
  }
  const int minBudget = std::min(400, std::max(100, manualMax / 5));
  m_adaptiveFeatureBudget = std::clamp(m_adaptiveFeatureBudget, minBudget, manualMax);
  const int requested = (m_adaptiveQuality && m_adaptiveQuality->isChecked()) ? m_adaptiveFeatureBudget : manualMax;
  if (!m_orb || m_orbFeatureBudget != requested) {
    m_orb = cv::ORB::create(requested);
    m_orbFeatureBudget = requested;
  }
  if (!m_matcher) {
    m_matcher = cv::BFMatcher::create(cv::NORM_HAMMING, false);
  }
}

void RealtimeCalibWidget::updateAdaptiveFeatureBudget(double procMs, bool trackingGood, double inlierRatio) {
  const int manualMax = m_maxFeatures ? m_maxFeatures->value() : 800;
  if (manualMax <= 0) return;
  const int minBudget = std::min(400, std::max(100, manualMax / 5));

  if (m_adaptiveFeatureBudget <= 0) {
    m_adaptiveFeatureBudget = manualMax;
  }

  if (procMs > 0.0) {
    if (m_procEmaMs <= 0.0) m_procEmaMs = procMs;
    else m_procEmaMs = 0.85 * m_procEmaMs + 0.15 * procMs;
  }

  if (!m_adaptiveQuality || !m_adaptiveQuality->isChecked()) {
    m_adaptiveFeatureBudget = manualMax;
    m_trackingFailStreak = 0;
    return;
  }

  m_adaptiveFeatureBudget = std::clamp(m_adaptiveFeatureBudget, minBudget, manualMax);
  if (trackingGood) m_trackingFailStreak = 0;
  else m_trackingFailStreak = std::min(m_trackingFailStreak + 1, 1000);

  const double targetMs = std::clamp((double)(m_updateMs ? m_updateMs->value() : 100) * 0.5, 8.0, 70.0);
  const bool latencyHigh = m_procEmaMs > targetMs * 1.10;
  const bool latencyLow = m_procEmaMs > 0.0 && m_procEmaMs < targetMs * 0.80;
  const bool weakTracking = !trackingGood || inlierRatio < 0.45 || m_trackingFailStreak >= 2;

  int nextBudget = m_adaptiveFeatureBudget;
  if (latencyHigh) {
    nextBudget -= std::max(24, nextBudget / 10);
  } else if (weakTracking && latencyLow) {
    nextBudget += std::max(20, nextBudget / 12);
  } else if (trackingGood && inlierRatio > 0.70 && latencyLow && nextBudget < manualMax) {
    nextBudget += std::max(8, nextBudget / 20);
  }

  m_adaptiveFeatureBudget = std::clamp(nextBudget, minBudget, manualMax);
}
#endif

void RealtimeCalibWidget::updateAdaptiveTelemetry(const QString& phase, double inlierRatio, int inliers, int matches) {
  if (!m_telemetry) return;
#if CIR_HAS_OPENCV
  const bool adaptiveOn = m_adaptiveQuality && m_adaptiveQuality->isChecked();
  const int manualMax = m_maxFeatures ? m_maxFeatures->value() : 0;
  const int feat = adaptiveOn ? std::max(1, m_adaptiveFeatureBudget) : manualMax;
  const QString ratioText = (inlierRatio >= 0.0)
                              ? QString("%1%").arg(inlierRatio * 100.0, 0, 'f', 1)
                              : "-";
  m_telemetry->setText(QString("Adaptive: %1 | ema=%2 ms | feat=%3/%4 | inlier=%5 (%6/%7) | fail=%8")
                         .arg(adaptiveOn ? "on" : "off")
                         .arg(m_procEmaMs, 0, 'f', 1)
                         .arg(feat)
                         .arg(manualMax)
                         .arg(ratioText)
                         .arg(inliers)
                         .arg(matches)
                         .arg(m_trackingFailStreak));
  if (!m_telemetryLogTimer.isValid() || m_telemetryLogTimer.elapsed() >= 1000) {
    qInfo().noquote() << QString("RealtimeAdaptive phase=%1 on=%2 ema_ms=%3 feat=%4/%5 inlier_ratio=%6 inliers=%7 matches=%8 fail_streak=%9")
                         .arg(phase)
                         .arg(adaptiveOn ? 1 : 0)
                         .arg(m_procEmaMs, 0, 'f', 1)
                         .arg(feat)
                         .arg(manualMax)
                         .arg(inlierRatio, 0, 'f', 3)
                         .arg(inliers)
                         .arg(matches)
                         .arg(m_trackingFailStreak);
    m_telemetryLogTimer.restart();
  }
#else
  (void)phase;
  (void)inlierRatio;
  (void)inliers;
  (void)matches;
  m_telemetry->setText("Adaptive: OpenCV unavailable");
#endif
}

void RealtimeCalibWidget::setProject(const cir::Project& project, const std::vector<cir::Mesh>& meshes) {
  m_project = project;
  m_meshes = meshes;
  m_channelCombo->clear();
  for (const auto& ch : project.channels) {
    m_channelCombo->addItem(QString::fromStdString(ch.id));
  }
  if (!project.channels.empty()) {
    m_activeIdx = 0;
    m_channelCombo->setCurrentIndex(0);
  }
  resetReference("project loaded");
}

void RealtimeCalibWidget::updateProjectMetadata(const cir::Project& project, const std::vector<cir::Mesh>& meshes) {
  int prev = m_activeIdx;
  m_project = project;
  m_meshes = meshes;
  m_channelCombo->blockSignals(true);
  m_channelCombo->clear();
  for (const auto& ch : project.channels) {
    m_channelCombo->addItem(QString::fromStdString(ch.id));
  }
  if (!project.channels.empty()) {
    m_activeIdx = std::min(prev, (int)project.channels.size()-1);
    if (m_activeIdx < 0) m_activeIdx = 0;
    m_channelCombo->setCurrentIndex(m_activeIdx);
  } else {
    m_activeIdx = 0;
  }
  m_channelCombo->blockSignals(false);
  resetReference("project updated");
}

void RealtimeCalibWidget::setMeshes(const std::vector<cir::Mesh>& meshes) {
  m_meshes = meshes;
}

void RealtimeCalibWidget::setActiveChannelIndex(int idx) {
  if (idx < 0 || idx >= m_channelCombo->count()) return;
  m_channelCombo->setCurrentIndex(idx);
}

void RealtimeCalibWidget::showStatus(const QString& s) {
  m_status->setText("Status: " + s);
}

void RealtimeCalibWidget::updatePreviewLabel(const QImage& img) {
  if (img.isNull()) return;
  QPixmap pm = QPixmap::fromImage(img.scaled(m_preview->size(), Qt::KeepAspectRatio, Qt::SmoothTransformation));
  m_preview->setPixmap(pm);
}

void RealtimeCalibWidget::resetReference(const QString& reason) {
  if (m_tracking) {
    m_tracking = false;
    m_btnTrack->setChecked(false);
    m_btnTrack->setText("Start Tracking");
  }
  m_haveReference = false;
  m_refMesh = cir::Mesh{};
  m_lastProcessedPtsNs = 0;
  m_procEmaMs = 0.0;
  m_trackingFailStreak = 0;
  m_adaptiveFeatureBudget = m_maxFeatures ? m_maxFeatures->value() : 0;
#if CIR_HAS_OPENCV
  m_refGray.release();
  m_refKeypoints.clear();
  m_refDesc.release();
  m_lastHomography.release();
  m_refWidth = 0;
  m_refHeight = 0;
#endif
  updateAdaptiveTelemetry(reason, -1.0, 0, 0);
  showStatus(reason);
}

void RealtimeCalibWidget::onStart() {
  if (m_source.IsRunning()) {
    showStatus("camera already running");
    return;
  }

  cir::video::SourceConfig cfg;
  cfg.prefer_nvidia = true;
  cfg.width = 1280;
  cfg.height = 720;
  cfg.fps = 30;

  const QString kind = m_srcCombo->currentText();
  const QString uri = m_uri->text().trimmed();
  if (uri.isEmpty()) {
    showStatus("source URI/device/pipeline is empty");
    return;
  }

  if (kind.startsWith("CSI")) {
    cfg.type = cir::video::SourceType::CSI;
    cfg.uri_or_path = uri.toStdString();
  } else if (kind.startsWith("USB")) {
    cfg.type = cir::video::SourceType::USB;
    cfg.uri_or_path = uri.toStdString();
  } else if (kind.startsWith("RTSP")) {
    cfg.type = cir::video::SourceType::RTSP;
    cfg.uri_or_path = uri.toStdString();
  } else {
    cfg.type = cir::video::SourceType::Custom;
    cfg.custom_pipeline = uri.toStdString();
  }

  const std::string pipeline = cir::video::BuildPipeline(cfg);

  if (!m_source.Start(pipeline)) {
    QMessageBox::warning(this, "GStreamer", "Failed to start pipeline:\n" + QString::fromStdString(pipeline));
    return;
  }

  m_btnStart->setEnabled(false);
  m_btnStop->setEnabled(true);
  m_lastFramePtsNs = 0;
  m_lastProcessedPtsNs = 0;
  m_procEmaMs = 0.0;
  m_trackingFailStreak = 0;
  m_adaptiveFeatureBudget = m_maxFeatures ? m_maxFeatures->value() : 0;
  updateAdaptiveTelemetry("camera running", -1.0, 0, 0);
  m_timer->start();
  showStatus("camera running");
}

void RealtimeCalibWidget::onStop() {
  m_timer->stop();
  const bool wasRunning = m_source.IsRunning();
  if (wasRunning) {
    m_source.Stop();
  }
  m_btnStart->setEnabled(true);
  m_btnStop->setEnabled(false);
  resetReference(wasRunning ? "camera stopped" : "camera idle");
}

void RealtimeCalibWidget::onSetReference() {
#if !CIR_HAS_OPENCV
  QMessageBox::warning(this, "OpenCV Missing", "OpenCV is required for feature matching.");
  return;
#else
  if (m_lastFrame.isNull()) {
    showStatus("no frame to set as reference");
    return;
  }

  if (m_project.channels.empty() || m_activeIdx < 0 || m_activeIdx >= (int)m_project.channels.size()) {
    showStatus("invalid channel");
    return;
  }

  cv::Mat gray = qimageToGray(m_lastFrame);
  if (gray.empty()) {
    showStatus("failed to convert reference frame");
    return;
  }

  ensureFeaturePipeline();
  if (!m_orb || !m_matcher) {
    showStatus("feature pipeline is not ready");
    return;
  }

  std::vector<cv::KeyPoint> refKp;
  cv::Mat refDesc;
  m_orb->detectAndCompute(gray, cv::noArray(), refKp, refDesc);

  if (refKp.size() < 8 || refDesc.empty()) {
    showStatus("not enough reference features");
    return;
  }

  // Store reference data
  m_refGray = gray;
  m_refKeypoints = refKp;
  m_refDesc = refDesc.clone();
  m_refWidth = gray.cols;
  m_refHeight = gray.rows;

  if (m_activeIdx < (int)m_meshes.size() && m_meshes[m_activeIdx].Valid()) {
    m_refMesh = m_meshes[m_activeIdx];
  } else if (!m_project.channels.empty()) {
    m_refMesh = cir::MeshGenerator::GenerateDefault(m_project, m_project.channels[m_activeIdx]);
  }

  if (!m_refMesh.Valid()) {
    resetReference("reference mesh is invalid");
    return;
  }

  m_haveReference = true;
  m_updateTimer.restart();
  m_lastHomography = cv::Mat();
  updateAdaptiveTelemetry("reference set", -1.0, 0, 0);
  showStatus(QString("reference set (%1 features)").arg((int)m_refKeypoints.size()));
#endif
}

void RealtimeCalibWidget::onToggleTracking() {
  if (!m_btnTrack->isChecked()) {
    m_tracking = false;
    m_btnTrack->setText("Start Tracking");
    updateAdaptiveTelemetry("tracking stopped", -1.0, 0, 0);
    showStatus("tracking stopped");
    return;
  }

  if (!m_source.IsRunning()) {
    m_btnTrack->setChecked(false);
    m_tracking = false;
    showStatus("start camera first");
    return;
  }

  if (!m_haveReference) {
    m_btnTrack->setChecked(false);
    m_tracking = false;
    showStatus("set reference first");
    return;
  }

  m_tracking = true;
  m_btnTrack->setText("Stop Tracking");
  updateAdaptiveTelemetry("tracking running", -1.0, 0, 0);
  showStatus("tracking running");
}

void RealtimeCalibWidget::onTick() {
  auto f = m_source.LatestFrame();
  if (f && f->width > 0 && f->height > 0 && f->bytes_per_row > 0) {
    QImage img;
    if (f->format == cir::video::VideoPixelFormat::RGBA16 && !f->rgba16.empty()) {
      QImage img16((const uchar*)f->rgba16.data(), f->width, f->height, f->bytes_per_row, QImage::Format_RGBA64);
      img = img16.convertToFormat(QImage::Format_RGBA8888);
    } else if (!f->rgba.empty()) {
      img = QImage((const uchar*)f->rgba.data(), f->width, f->height, f->bytes_per_row, QImage::Format_RGBA8888);
    } else {
      showStatus("frame payload is empty");
    }
    if (!img.isNull()) {
      m_lastFrame = img.copy();
      m_lastFramePtsNs = f->pts_ns;
    }
  }

  if (m_lastFrame.isNull()) return;

  if (!m_tracking) {
    updatePreviewLabel(m_lastFrame);
    return;
  }

#if !CIR_HAS_OPENCV
  updatePreviewLabel(m_lastFrame);
  showStatus("OpenCV missing");
  return;
#else
  QElapsedTimer procTimer;
  procTimer.start();

  const auto failTracking = [this, &procTimer](const QString& msg) {
    updateAdaptiveFeatureBudget((double)procTimer.elapsed(), false, 0.0);
    updateAdaptiveTelemetry(msg, 0.0, 0, 0);
    updatePreviewLabel(m_lastFrame);
    showStatus(msg);
  };

  if (!m_haveReference || !m_refMesh.Valid()) {
    failTracking("reference not ready");
    return;
  }

  if (m_lastFramePtsNs != 0 && m_lastFramePtsNs == m_lastProcessedPtsNs) {
    updatePreviewLabel(m_lastFrame);
    return;
  }

  if (m_updateTimer.isValid() && m_updateTimer.elapsed() < m_updateMs->value()) {
    updatePreviewLabel(m_lastFrame);
    return;
  }
  m_updateTimer.restart();
  m_lastProcessedPtsNs = m_lastFramePtsNs;

  cv::Mat gray = qimageToGray(m_lastFrame);
  if (gray.empty()) {
    failTracking("frame convert failed");
    return;
  }

  ensureFeaturePipeline();
  if (!m_orb || !m_matcher) {
    failTracking("feature pipeline is not ready");
    return;
  }

  std::vector<cv::KeyPoint> kp;
  cv::Mat desc;
  m_orb->detectAndCompute(gray, cv::noArray(), kp, desc);

  if (kp.size() < 8 || desc.empty() || m_refDesc.empty()) {
    failTracking("not enough features");
    return;
  }

  const double ratio = m_ratio->value();
  std::vector<std::vector<cv::DMatch>> knn;
  m_matcher->knnMatch(desc, m_refDesc, knn, 2);

  std::vector<cv::Point2f> currPts;
  std::vector<cv::Point2f> refPts;
  currPts.reserve(knn.size());
  refPts.reserve(knn.size());

  for (const auto& m : knn) {
    if (m.size() < 2) continue;
    if (m[0].distance < ratio * m[1].distance) {
      currPts.push_back(kp[m[0].queryIdx].pt);
      refPts.push_back(m_refKeypoints[m[0].trainIdx].pt);
    }
  }

  if ((int)currPts.size() < m_minMatches->value()) {
    failTracking(QString("matches too low (%1)").arg((int)currPts.size()));
    return;
  }

  cv::Mat inlierMask;
  cv::Mat H = cv::findHomography(refPts, currPts, cv::RANSAC, m_ransac->value(), inlierMask);
  if (H.empty()) {
    failTracking("homography failed");
    return;
  }

  H = normalizeHomography(H);

  const double smooth = m_smooth->value();
  if (!m_lastHomography.empty() && smooth > 0.0) {
    H = normalizeHomography((1.0 - smooth) * H + smooth * m_lastHomography);
  }
  m_lastHomography = H.clone();

  const int inliers = inlierMask.empty() ? 0 : cv::countNonZero(inlierMask);
  const int minInliers = std::max(4, m_minMatches->value() / 2);
  if (inliers < minInliers) {
    failTracking(QString("inliers too low (%1/%2)").arg(inliers).arg((int)currPts.size()));
    return;
  }
  const double inlierRatio = currPts.empty() ? 0.0 : ((double)inliers / (double)currPts.size());
  updateAdaptiveFeatureBudget((double)procTimer.elapsed(), true, inlierRatio);
  updateAdaptiveTelemetry("tracking ok", inlierRatio, inliers, (int)currPts.size());

  if (m_autoApply->isChecked()) {
    const float w = (float)(m_refWidth > 1 ? (m_refWidth - 1) : 1);
    const float h = (float)(m_refHeight > 1 ? (m_refHeight - 1) : 1);

    cir::Mesh mesh = m_refMesh;
    for (auto& vtx : mesh.vertices) {
      const double x = vtx.u * w;
      const double y = vtx.v * h;
      double denom = H.at<double>(2,0)*x + H.at<double>(2,1)*y + H.at<double>(2,2);
      if (std::abs(denom) < 1e-9) denom = 1.0;
      double nx = (H.at<double>(0,0)*x + H.at<double>(0,1)*y + H.at<double>(0,2)) / denom;
      double ny = (H.at<double>(1,0)*x + H.at<double>(1,1)*y + H.at<double>(1,2)) / denom;
      float uu = (float)(nx / w);
      float vv = (float)(ny / h);
      vtx.u = std::min(1.0f, std::max(0.0f, uu));
      vtx.v = std::min(1.0f, std::max(0.0f, vv));
    }

    if (m_activeIdx >= 0 && m_activeIdx < (int)m_project.channels.size()) {
      emit meshSuggested(m_activeIdx, mesh);
    }
  }

  const int featureBudgetNow = (m_adaptiveQuality && m_adaptiveQuality->isChecked())
                                 ? std::max(1, m_adaptiveFeatureBudget)
                                 : m_maxFeatures->value();
  showStatus(QString("matches=%1, inliers=%2, feat=%3")
               .arg((int)currPts.size())
               .arg(inliers)
               .arg(featureBudgetNow));

  cv::Mat vis;
  cv::cvtColor(gray, vis, cv::COLOR_GRAY2BGR);
  if (m_inlierOverlay && m_inlierOverlay->isChecked()) {
    for (int i = 0; i < inlierMask.rows && i < (int)currPts.size(); ++i) {
      if (inlierMask.at<uchar>(i)) {
        cv::circle(vis, currPts[(size_t)i], 3, cv::Scalar(0, 255, 0), -1, cv::LINE_AA);
      }
    }
    std::vector<cv::Point2f> refCorners;
    refCorners.reserve(4);
    refCorners.push_back(cv::Point2f(0.0f, 0.0f));
    refCorners.push_back(cv::Point2f((float)std::max(0, m_refWidth - 1), 0.0f));
    refCorners.push_back(cv::Point2f((float)std::max(0, m_refWidth - 1), (float)std::max(0, m_refHeight - 1)));
    refCorners.push_back(cv::Point2f(0.0f, (float)std::max(0, m_refHeight - 1)));
    std::vector<cv::Point2f> warpedCorners;
    cv::perspectiveTransform(refCorners, warpedCorners, H);
    if (warpedCorners.size() == 4) {
      cv::line(vis, warpedCorners[0], warpedCorners[1], cv::Scalar(0, 220, 255), 2, cv::LINE_AA);
      cv::line(vis, warpedCorners[1], warpedCorners[2], cv::Scalar(0, 220, 255), 2, cv::LINE_AA);
      cv::line(vis, warpedCorners[2], warpedCorners[3], cv::Scalar(0, 220, 255), 2, cv::LINE_AA);
      cv::line(vis, warpedCorners[3], warpedCorners[0], cv::Scalar(0, 220, 255), 2, cv::LINE_AA);
    }
  } else {
    cv::drawKeypoints(gray, kp, vis, cv::Scalar(0, 255, 0));
  }
  updatePreviewLabel(matToQImageRgb(vis));
#endif
}

} // namespace calib_ui
