#include "AutoAssistWidget.hpp"

#include <cir/MeshGenerator.hpp>
#include <cir/video/PipelineBuilder.hpp>

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QMessageBox>
#include <QPixmap>
#include <QDebug>

#include <algorithm>
#include <cmath>

#if CIR_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
  #include <opencv2/calib3d.hpp>
  #include <opencv2/imgcodecs.hpp>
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

static cir::Mesh makeIdentityMesh(int gridW, int gridH) {
  cir::Mesh mesh;
  mesh.grid_w = gridW;
  mesh.grid_h = gridH;
  mesh.vertices.resize((size_t)gridW * (size_t)gridH);

  for (int y = 0; y < gridH; ++y) {
    for (int x = 0; x < gridW; ++x) {
      const float s = (gridW <= 1) ? 0.0f : (float)x / (float)(gridW - 1);
      const float t = (gridH <= 1) ? 0.0f : (float)y / (float)(gridH - 1);
      cir::MeshVertex v{};
      v.pos_x = 2.0f * s - 1.0f;
      v.pos_y = 1.0f - 2.0f * t;
      v.u = s;
      v.v = t;
      mesh.vertices[(size_t)y * (size_t)gridW + (size_t)x] = v;
    }
  }
  return mesh;
}

AutoAssistWidget::AutoAssistWidget(QWidget* parent)
  : QWidget(parent) {

  auto* root = new QHBoxLayout(this);

  // left controls
  auto* left = new QVBoxLayout();
  auto* box = new QGroupBox("Auto Assist (Phase 6)");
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

  m_btnStart = new QPushButton("Start");
  m_btnStop = new QPushButton("Stop");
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

  m_btnCapture = new QPushButton("Capture Frame");
  m_btnDetect = new QPushButton("Detect + Suggest Mesh");
  m_btnCapture->setEnabled(false);
  m_btnDetect->setEnabled(false);
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnCapture, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_btnDetect, row, 1);
  ++row;

  m_boardCols = new QSpinBox();
  m_boardCols->setRange(2, 50);
  m_boardCols->setValue(11);
  m_boardRows = new QSpinBox();
  m_boardRows->setRange(2, 50);
  m_boardRows->setValue(6);

  grid->addWidget(makeFormLabel("Checker cols (inner)", box), row, 0);
  grid->addWidget(m_boardCols, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("Checker rows (inner)", box), row, 0);
  grid->addWidget(m_boardRows, row, 1);
  ++row;

  m_numCorr = new QSpinBox();
  m_numCorr->setRange(4, 4000);
  m_numCorr->setValue(30);
  grid->addWidget(makeFormLabel("#Correspondences (K)", box), row, 0);
  grid->addWidget(m_numCorr, row, 1);
  ++row;

  m_ransac = new QDoubleSpinBox();
  m_ransac->setRange(0.5, 20.0);
  m_ransac->setValue(3.0);
  m_ransac->setSingleStep(0.5);
  grid->addWidget(makeFormLabel("RANSAC thresh (px)", box), row, 0);
  grid->addWidget(m_ransac, row, 1);
  ++row;

  m_refine = new QCheckBox("Sub-pixel refine (cornerSubPix)");
  m_refine->setChecked(true);
  grid->addWidget(makeFormLabel("", box), row, 0);
  grid->addWidget(m_refine, row, 1);
  ++row;

#if !CIR_HAS_OPENCV
  auto* warn = new QLabel("OpenCV not found at build time.\nCheckerboard detection + homography requires OpenCV.");
  warn->setWordWrap(true);
  warn->setStyleSheet("color: orange;");
  grid->addWidget(makeFormLabel("Warning", box), row, 0);
  grid->addWidget(warn, row, 1);
  ++row;
  m_btnDetect->setEnabled(false);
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

  root->addLayout(left, 0);
  root->addLayout(right, 1);

  m_timer = new QTimer(this);
  m_timer->setInterval(30);

  connect(m_btnStart, &QPushButton::clicked, this, &AutoAssistWidget::onStart);
  connect(m_btnStop, &QPushButton::clicked, this, &AutoAssistWidget::onStop);
  connect(m_btnCapture, &QPushButton::clicked, this, &AutoAssistWidget::onCapture);
  connect(m_btnDetect, &QPushButton::clicked, this, &AutoAssistWidget::onDetectAndSuggest);
  connect(m_timer, &QTimer::timeout, this, &AutoAssistWidget::onTick);

  connect(m_channelCombo, QOverload<int>::of(&QComboBox::currentIndexChanged),
          this, [this](int idx){
            m_activeIdx = idx;
            refreshUiState();
          });
  refreshUiState();
}

AutoAssistWidget::~AutoAssistWidget() {
  onStop();
}

void AutoAssistWidget::setProject(const cir::Project& project) {
  m_project = project;
  m_channelCombo->clear();
  for (const auto& ch : project.channels) {
    m_channelCombo->addItem(QString::fromStdString(ch.id));
  }
  if (!project.channels.empty()) {
    m_activeIdx = 0;
    m_channelCombo->setCurrentIndex(0);
  } else {
    m_activeIdx = 0;
  }
  m_captured = QImage{};
  refreshUiState();
}

void AutoAssistWidget::updateProjectMetadata(const cir::Project& project) {
  // Preserve selection if possible
  int prev = m_activeIdx;
  m_project = project;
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
  m_captured = QImage{};
  refreshUiState();
}

void AutoAssistWidget::setActiveChannelIndex(int idx) {
  if (idx < 0 || idx >= m_channelCombo->count()) return;
  m_channelCombo->setCurrentIndex(idx);
  refreshUiState();
}

void AutoAssistWidget::showStatus(const QString& s) {
  m_status->setText("Status: " + s);
}

bool AutoAssistWidget::canDetect() const {
  const bool hasChannel = !m_project.channels.empty() &&
                          m_activeIdx >= 0 &&
                          m_activeIdx < (int)m_project.channels.size();
#if CIR_HAS_OPENCV
  return hasChannel && !m_captured.isNull();
#else
  return false;
#endif
}

void AutoAssistWidget::refreshUiState() {
  const bool running = m_source.IsRunning();
  m_btnStart->setEnabled(!running);
  m_btnStop->setEnabled(running);
  m_btnCapture->setEnabled(!m_lastFrame.isNull());
  m_btnDetect->setEnabled(canDetect());
}

void AutoAssistWidget::updatePreviewLabel(const QImage& img) {
  if (img.isNull()) return;
  QPixmap pm = QPixmap::fromImage(img.scaled(m_preview->size(), Qt::KeepAspectRatio));
  m_preview->setPixmap(pm);
}

void AutoAssistWidget::onStart() {
  if (m_source.IsRunning()) {
    showStatus("already running");
    refreshUiState();
    return;
  }

  cir::video::SourceConfig cfg;
  cfg.prefer_nvidia = true;
  cfg.width = 1280;
  cfg.height = 720;
  cfg.fps = 30;

  const QString kind = m_srcCombo->currentText();
  const QString uri = m_uri->text().trimmed();

  if (kind.startsWith("CSI")) {
    cfg.type = cir::video::SourceType::CSI;
    // uri is sensor-id (int); default to 0 when left blank.
    cfg.uri_or_path = uri.isEmpty() ? std::string("0") : uri.toStdString();
  } else if (kind.startsWith("USB")) {
    if (uri.isEmpty()) {
      showStatus("source path is empty");
      return;
    }
    cfg.type = cir::video::SourceType::USB;
    cfg.uri_or_path = uri.toStdString(); // /dev/video0
  } else if (kind.startsWith("RTSP")) {
    if (uri.isEmpty()) {
      showStatus("RTSP URI is empty");
      return;
    }
    cfg.type = cir::video::SourceType::RTSP;
    cfg.uri_or_path = uri.toStdString();
  } else {
    if (uri.isEmpty()) {
      showStatus("custom pipeline is empty");
      return;
    }
    cfg.type = cir::video::SourceType::Custom;
    cfg.custom_pipeline = uri.toStdString();
  }

  const std::string pipeline = cir::video::BuildPipeline(cfg);

  if (!m_source.Start(pipeline)) {
    QMessageBox::warning(this, "GStreamer", "Failed to start pipeline:\n" + QString::fromStdString(pipeline));
    showStatus("failed to start source");
    refreshUiState();
    return;
  }

  m_timer->start();
  showStatus("running");
  refreshUiState();
}

void AutoAssistWidget::onStop() {
  m_timer->stop();
  if (m_source.IsRunning()) {
    m_source.Stop();
  }
  showStatus("stopped");
  refreshUiState();
}

void AutoAssistWidget::onTick() {
  // Pull latest frame (CPU RGBA) for preview/capture
  auto f = m_source.LatestFrame();
  if (f) {
    QImage img;
    if (f->format == cir::video::VideoPixelFormat::RGBA16 && !f->rgba16.empty()) {
      QImage img16((const uchar*)f->rgba16.data(), f->width, f->height, f->bytes_per_row, QImage::Format_RGBA64);
      img = img16.convertToFormat(QImage::Format_RGBA8888);
    } else if (!f->rgba.empty()) {
      img = QImage((const uchar*)f->rgba.data(), f->width, f->height, f->bytes_per_row, QImage::Format_RGBA8888);
    } else {
      return;
    }
    m_lastFrame = img.copy();
    updatePreviewLabel(m_lastFrame);
    refreshUiState();
  }
}

void AutoAssistWidget::onCapture() {
  if (m_lastFrame.isNull()) {
    showStatus("no frame to capture");
    return;
  }
  m_captured = m_lastFrame.copy();
  showStatus("captured frame (" + QString::number(m_captured.width()) + "x" + QString::number(m_captured.height()) + ")");
  refreshUiState();
}

#if CIR_HAS_OPENCV
static cv::Mat qimageToBgr(const QImage& img) {
  QImage rgba = img.convertToFormat(QImage::Format_RGBA8888);
  cv::Mat m(rgba.height(), rgba.width(), CV_8UC4, (void*)rgba.bits(), rgba.bytesPerLine());
  cv::Mat bgr;
  cv::cvtColor(m, bgr, cv::COLOR_RGBA2BGR);
  return bgr.clone();
}

static std::vector<int> pickCorrespondenceIndices(int total, int K, int boardCols, int boardRows) {
  // Always include 4 corners if possible, then fill uniformly.
  std::vector<int> idx;
  idx.reserve(K);

  if (total <= 0) return idx;
  K = std::min(K, total);

  auto addUnique = [&](int i) {
    if (i < 0 || i >= total) return;
    if (std::find(idx.begin(), idx.end(), i) == idx.end()) idx.push_back(i);
  };

  // corners for a row-major checkerboard.
  if (boardCols > 1 && boardRows > 1 && total == boardCols * boardRows) {
    addUnique(0);
    addUnique(boardCols - 1);
    addUnique((boardRows - 1) * boardCols);
    addUnique((boardRows * boardCols) - 1);
    addUnique((boardRows / 2) * boardCols + (boardCols / 2));
  } else {
    addUnique(0);
    addUnique(total - 1);
    addUnique(total / 2);
  }

  // Uniform fill
  if ((int)idx.size() < K) {
    const double step = (K > 1) ? (double)(total - 1) / (double)(K - 1) : 0.0;
    for (int k=0; k<K && (int)idx.size()<K; ++k) {
      int i = (int)std::lround(k*step);
      addUnique(i);
    }
  }
  // If still missing (due to duplicates), just fill sequentially
  for (int i=0; (int)idx.size()<K && i<total; ++i) addUnique(i);

  return idx;
}
#endif

bool AutoAssistWidget::buildSuggestedMesh(const QImage& captured,
                                          int gridW, int gridH,
                                          int boardCols, int boardRows,
                                          int K, double ransacThreshPx,
                                          bool refineSubpix,
                                          cir::Mesh& outMesh) {
  if (gridW <= 0 || gridH <= 0) {
    showStatus("invalid mesh grid size");
    outMesh = cir::Mesh{};
    return false;
  }
  outMesh = makeIdentityMesh(gridW, gridH);

#if !CIR_HAS_OPENCV
  (void)captured; (void)boardCols; (void)boardRows; (void)K; (void)ransacThreshPx; (void)refineSubpix;
  return false;
#else
  if (captured.isNull()) {
    showStatus("captured frame is empty");
    return false;
  }
  if (captured.width() < 2 || captured.height() < 2) {
    showStatus("captured frame is too small");
    return false;
  }
  if (boardCols < 2 || boardRows < 2) {
    showStatus("invalid checkerboard dimensions");
    return false;
  }

  cv::Mat bgr = qimageToBgr(captured);
  cv::Mat gray;
  cv::cvtColor(bgr, gray, cv::COLOR_BGR2GRAY);

  const cv::Size patternSize(boardCols, boardRows);
  std::vector<cv::Point2f> corners;

  bool ok = false;
  // Robust detector (SB) if available
#if defined(CV_VERSION_MAJOR) && (CV_VERSION_MAJOR >= 4)
  ok = cv::findChessboardCornersSB(gray, patternSize, corners,
                                   cv::CALIB_CB_NORMALIZE_IMAGE | cv::CALIB_CB_EXHAUSTIVE);
#endif

  if (!ok) {
    // fallback
    ok = cv::findChessboardCorners(gray, patternSize, corners,
                                   cv::CALIB_CB_ADAPTIVE_THRESH | cv::CALIB_CB_NORMALIZE_IMAGE);
  }

  if (!ok || (int)corners.size() != boardCols*boardRows) {
    showStatus("checkerboard not found");
    return false;
  }

  if (refineSubpix) {
    cv::cornerSubPix(gray, corners, cv::Size(5,5), cv::Size(-1,-1),
                     cv::TermCriteria(cv::TermCriteria::EPS + cv::TermCriteria::COUNT, 50, 0.01));
  }

  const int total = (int)corners.size();
  K = std::max(4, std::min(K, total));
  std::vector<int> sel = pickCorrespondenceIndices(total, K, boardCols, boardRows);

  std::vector<cv::Point2f> camPts;
  std::vector<cv::Point2f> idealPts;
  camPts.reserve(sel.size());
  idealPts.reserve(sel.size());

  // Ideal points on plane in normalized coordinates [0..1]
  for (int idx : sel) {
    int r = idx / boardCols;
    int c = idx % boardCols;
    float u = (boardCols <= 1) ? 0.0f : (float)c / (float)(boardCols - 1);
    float v = (boardRows <= 1) ? 0.0f : (float)r / (float)(boardRows - 1);
    camPts.push_back(corners[idx]);
    idealPts.push_back(cv::Point2f(u, v));
  }

  cv::Mat inlierMask;
  cv::Mat H = cv::findHomography(camPts, idealPts, cv::RANSAC, ransacThreshPx, inlierMask);

  if (H.empty()) {
    showStatus("findHomography failed");
    return false;
  }

  cv::Mat H64;
  H.convertTo(H64, CV_64F);

  int inliers = inlierMask.empty() ? 0 : cv::countNonZero(inlierMask);
  showStatus(QString("homography OK. corners=%1, K=%2, inliers=%3")
             .arg(total).arg((int)sel.size()).arg(inliers));

  // Build UV by mapping output normalized coords (treated as camera normalized coords) -> ideal plane
  const float W = (float)captured.width();
  const float Himg = (float)captured.height();

  for (auto& vtx : outMesh.vertices) {
    // vtx.pos is NDC [-1..1], convert to normalized [0..1] in top-left origin
    float out_u = (vtx.pos_x * 0.5f) + 0.5f;
    float out_v = 1.0f - ((vtx.pos_y * 0.5f) + 0.5f);

    float cx = out_u * (W - 1.0f);
    float cy = out_v * (Himg - 1.0f);

    // Apply homography: [u,v,w]^T = H*[cx,cy,1]^T
    double x = cx, y = cy;
    double denom = H64.at<double>(2,0)*x + H64.at<double>(2,1)*y + H64.at<double>(2,2);
    if (std::abs(denom) < 1e-9) denom = 1.0;
    double u = (H64.at<double>(0,0)*x + H64.at<double>(0,1)*y + H64.at<double>(0,2)) / denom;
    double v = (H64.at<double>(1,0)*x + H64.at<double>(1,1)*y + H64.at<double>(1,2)) / denom;

    // Clamp
    float uu = std::max(0.0f, std::min(1.0f, (float)u));
    float vv = std::max(0.0f, std::min(1.0f, (float)v));
    vtx.u = uu;
    vtx.v = vv;
  }

  // Draw debug overlay on preview
  cv::Mat vis;
  cv::cvtColor(gray, vis, cv::COLOR_GRAY2BGR);
  cv::drawChessboardCorners(vis, patternSize, corners, ok);

  cv::cvtColor(vis, vis, cv::COLOR_BGR2RGB);
  QImage dbg(vis.data, vis.cols, vis.rows, vis.step, QImage::Format_RGB888);
  updatePreviewLabel(dbg.copy());

  return true;
#endif
}

void AutoAssistWidget::onDetectAndSuggest() {
#if !CIR_HAS_OPENCV
  QMessageBox::warning(this, "OpenCV Missing", "OpenCV is required for detection.");
  return;
#else
  if (m_project.channels.empty()) {
    showStatus("no channels in project");
    return;
  }
  if (m_activeIdx < 0 || m_activeIdx >= (int)m_project.channels.size()) {
    showStatus("invalid active channel");
    return;
  }

  if (m_captured.isNull()) {
    showStatus("capture a frame first");
    return;
  }

  const auto& ch = m_project.channels[m_activeIdx];
  const int gridW = ch.mesh.grid_w;
  const int gridH = ch.mesh.grid_h;
  const int cols = m_boardCols->value();
  const int rows = m_boardRows->value();
  const int K = m_numCorr->value();
  const double thr = m_ransac->value();
  const bool refine = m_refine->isChecked();

  cir::Mesh mesh;
  if (!buildSuggestedMesh(m_captured, gridW, gridH, cols, rows, K, thr, refine, mesh)) {
    return;
  }
  emit meshSuggested(m_activeIdx, mesh);
#endif
}

} // namespace calib_ui
