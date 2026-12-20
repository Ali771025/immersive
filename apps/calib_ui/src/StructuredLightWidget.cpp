#include "StructuredLightWidget.hpp"
#include "PatternWindow.hpp"

#include <algorithm>

#include <QHBoxLayout>
#include <QVBoxLayout>
#include <QGridLayout>
#include <QGroupBox>
#include <QImage>
#include <QPixmap>
#include <QGuiApplication>
#include <QScreen>
#include <QMetaObject>
#include <QDateTime>

#include <chrono>
#include <array>
#include <cstring>
#include <cmath>
#include <exception>

#include <cir/ProjectIO.hpp>
#include <cir/MeshIO.hpp>
#include <cir/video/PipelineBuilder.hpp>

#include <cir/calib/GrayCode.hpp>
#include <cir/calib/StructuredLightDecoder.hpp>
#include <cir/calib/BlendAuto.hpp>
#include <cir/calib/Photometric.hpp>
#include <cir/calib/ColorCalib.hpp>
#include <cir/calib/DriftDetect.hpp>
#include <cir/calib/MapIO.hpp>

#if CIR_CALIB_HAS_OPENCV
  #include <opencv2/imgproc.hpp>
  #include <opencv2/imgcodecs.hpp>
#endif

namespace calib_ui {

enum class MultiplexMode {
  Sequential = 0,
  RgbChannels = 1,
  TimeSlice = 2
};

using SteadyClock = std::chrono::steady_clock;

static long long elapsedMsSince(const SteadyClock::time_point& t0) {
  return std::chrono::duration_cast<std::chrono::milliseconds>(SteadyClock::now() - t0).count();
}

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

static QImage makeSolidImage(int w, int h, const QColor& c) {
  QImage img(w, h, QImage::Format_RGB32);
  img.fill(c);
  return img;
}

#if CIR_CALIB_HAS_OPENCV
static cv::Mat frameToMatRGBA(const cir::video::VideoFramePtr& f) {
  if (!f) return {};
  if (f->format == cir::video::VideoPixelFormat::RGBA16 && !f->rgba16.empty()) {
    cv::Mat m16(f->height, f->width, CV_16UC4, const_cast<uint16_t*>(f->rgba16.data()), f->bytes_per_row);
    cv::Mat m8;
    m16.convertTo(m8, CV_8UC4, 1.0 / 257.0);
    return m8;
  }
  cv::Mat m(f->height, f->width, CV_8UC4, const_cast<uint8_t*>(f->rgba.data()), f->bytes_per_row);
  return m.clone(); // deep copy
}

static cv::Mat toGrayU8(const cv::Mat& rgba) {
  cv::Mat g;
  if (rgba.empty()) return g;
  if (rgba.type() == CV_8UC4) cv::cvtColor(rgba, g, cv::COLOR_RGBA2GRAY);
  else if (rgba.type() == CV_8UC3) cv::cvtColor(rgba, g, cv::COLOR_BGR2GRAY);
  else if (rgba.type() == CV_8UC1) g = rgba.clone();
  else rgba.convertTo(g, CV_8UC1);
  return g;
}

static cv::Mat grayU8ToFloat01(const cv::Mat& g) {
  cv::Mat f;
  g.convertTo(f, CV_32F, 1.0/255.0);
  return f;
}

static QImage matGrayToQImage(const cv::Mat& g) {
  QImage img(g.cols, g.rows, QImage::Format_Grayscale8);
  for (int y=0;y<g.rows;++y) {
    std::memcpy(img.scanLine(y), g.ptr<uint8_t>(y), (size_t)g.cols);
  }
  return img;
}

static cv::Mat makeDotPatternMat(int w, int h, int spacingPx) {
  spacingPx = std::max(4, spacingPx);
  const int radius = std::max(1, spacingPx / 10);
  cv::Mat img(h, w, CV_8U, cv::Scalar(0));
  for (int y = spacingPx/2; y < h; y += spacingPx) {
    for (int x = spacingPx/2; x < w; x += spacingPx) {
      cv::circle(img, cv::Point(x,y), radius, cv::Scalar(255), -1, cv::LINE_AA);
    }
  }
  return img;
}

static QImage matGrayToTintedQImage(const cv::Mat& g, int channel) {
  QImage img(g.cols, g.rows, QImage::Format_RGBA8888);
  for (int y=0; y<g.rows; ++y) {
    const uint8_t* src = g.ptr<uint8_t>(y);
    uint8_t* dst = img.scanLine(y);
    for (int x=0; x<g.cols; ++x) {
      uint8_t v = src[x];
      uint8_t* px = dst + x*4;
      px[0] = (channel == 0) ? v : 0;
      px[1] = (channel == 1) ? v : 0;
      px[2] = (channel == 2) ? v : 0;
      px[3] = 255;
    }
  }
  return img;
}

// Bilinear sample from a CV_16U image using normalized UV (0..1)
static uint16_t sampleU16Bilinear(const cv::Mat& img16, float u, float v) {
  if (img16.empty() || img16.cols <= 0 || img16.rows <= 0) return 0;
  u = std::max(0.0f, std::min(1.0f, u));
  v = std::max(0.0f, std::min(1.0f, v));
  float x = u * (img16.cols - 1);
  float y = v * (img16.rows - 1);
  int x0 = (int)std::floor(x);
  int y0 = (int)std::floor(y);
  int x1 = std::min(x0+1, img16.cols-1);
  int y1 = std::min(y0+1, img16.rows-1);
  float fx = x - x0;
  float fy = y - y0;
  float a = (float)img16.at<uint16_t>(y0,x0);
  float b = (float)img16.at<uint16_t>(y0,x1);
  float c = (float)img16.at<uint16_t>(y1,x0);
  float d = (float)img16.at<uint16_t>(y1,x1);
  float ab = a + (b-a)*fx;
  float cd = c + (d-c)*fx;
  float val = ab + (cd-ab)*fy;
  return (uint16_t)std::lround(std::max(0.0f, std::min(65535.0f, val)));
}

// Bilinear sample from CV_32FC2 uv map using normalized coords in projector space
static cv::Vec2f sampleUVMap(const cv::Mat& uv, float u, float v) {
  if (uv.empty() || uv.cols <= 0 || uv.rows <= 0) {
    return cv::Vec2f(u, v);
  }
  u = std::max(0.0f, std::min(1.0f, u));
  v = std::max(0.0f, std::min(1.0f, v));
  float x = u * (uv.cols - 1);
  float y = v * (uv.rows - 1);
  int x0 = (int)std::floor(x);
  int y0 = (int)std::floor(y);
  int x1 = std::min(x0+1, uv.cols-1);
  int y1 = std::min(y0+1, uv.rows-1);
  float fx = x - x0;
  float fy = y - y0;
  cv::Vec2f a = uv.at<cv::Vec2f>(y0,x0);
  cv::Vec2f b = uv.at<cv::Vec2f>(y0,x1);
  cv::Vec2f c = uv.at<cv::Vec2f>(y1,x0);
  cv::Vec2f d = uv.at<cv::Vec2f>(y1,x1);
  cv::Vec2f ab = a + (b-a)*fx;
  cv::Vec2f cd = c + (d-c)*fx;
  return ab + (cd-ab)*fy;
}
#endif

StructuredLightWidget::StructuredLightWidget(QWidget* parent) : QWidget(parent) {
  auto main = new QVBoxLayout(this);

  auto grpCam = new QGroupBox("Camera (GStreamer)", this);
  auto camGrid = new QGridLayout(grpCam);
  configureGrid(camGrid);
  int camRow = 0;

  m_srcCombo = new QComboBox(this);
  m_srcCombo->addItems({"CSI (nvarguscamerasrc)", "USB (/dev/videoX)", "RTSP", "Custom pipeline"});
  m_uri = new QLineEdit(this);
  m_uri->setPlaceholderText("rtsp://...  or  /dev/video0  or  0 (CSI sensor id)");

  m_customPipeline = new QLineEdit(this);
  m_customPipeline->setPlaceholderText("pipeline ending in: appsink name=sink ...");

  m_camW = new QSpinBox(this); m_camW->setRange(320, 4096); m_camW->setValue(1280);
  m_camH = new QSpinBox(this); m_camH->setRange(240, 2160); m_camH->setValue(720);
  m_camFps = new QSpinBox(this); m_camFps->setRange(1, 120); m_camFps->setValue(30);

  camGrid->addWidget(makeFormLabel("Source", grpCam), camRow, 0);
  camGrid->addWidget(m_srcCombo, camRow, 1);
  ++camRow;
  camGrid->addWidget(makeFormLabel("URI / device", grpCam), camRow, 0);
  camGrid->addWidget(m_uri, camRow, 1);
  ++camRow;
  camGrid->addWidget(makeFormLabel("Custom pipeline", grpCam), camRow, 0);
  camGrid->addWidget(m_customPipeline, camRow, 1);
  ++camRow;
  camGrid->addWidget(makeFormLabel("Width", grpCam), camRow, 0);
  camGrid->addWidget(m_camW, camRow, 1);
  ++camRow;
  camGrid->addWidget(makeFormLabel("Height", grpCam), camRow, 0);
  camGrid->addWidget(m_camH, camRow, 1);
  ++camRow;
  camGrid->addWidget(makeFormLabel("FPS", grpCam), camRow, 0);
  camGrid->addWidget(m_camFps, camRow, 1);
  ++camRow;

  auto rowBtns = new QWidget(grpCam);
  auto rowBtnsLayout = new QHBoxLayout(rowBtns);
  rowBtnsLayout->setContentsMargins(0, 0, 0, 0);
  rowBtnsLayout->setSpacing(6);
  m_btnStart = new QPushButton("Start Camera", this);
  m_btnStop = new QPushButton("Stop Camera", this);
  rowBtnsLayout->addWidget(m_btnStart);
  rowBtnsLayout->addWidget(m_btnStop);
  camGrid->addWidget(makeFormLabel("", grpCam), camRow, 0);
  camGrid->addWidget(rowBtns, camRow, 1);
  ++camRow;

  main->addWidget(grpCam);

  auto grpOpts = new QGroupBox("Structured Light Options", this);
  auto optGrid = new QGridLayout(grpOpts);
  configureGrid(optGrid);
  int optRow = 0;

  m_settleMs = new QSpinBox(this); m_settleMs->setRange(0, 2000); m_settleMs->setValue(150);

  m_minContrast = new QDoubleSpinBox(this); m_minContrast->setRange(0.01, 1.0); m_minContrast->setSingleStep(0.01); m_minContrast->setValue(0.15);
  m_bitConfidence = new QDoubleSpinBox(this); m_bitConfidence->setRange(0.01, 1.0); m_bitConfidence->setSingleStep(0.01); m_bitConfidence->setValue(0.08);

  m_gainMin = new QDoubleSpinBox(this); m_gainMin->setRange(0.1, 3.0); m_gainMin->setValue(0.6);
  m_gainMax = new QDoubleSpinBox(this); m_gainMax->setRange(0.1, 3.0); m_gainMax->setValue(1.4);

  m_dropFrames = new QSpinBox(this); m_dropFrames->setRange(0, 10); m_dropFrames->setValue(2);
  m_baselineSize = new QSpinBox(this); m_baselineSize->setRange(16, 256); m_baselineSize->setSingleStep(16); m_baselineSize->setValue(64);
  m_driftThreshold = new QDoubleSpinBox(this); m_driftThreshold->setRange(0.1, 50.0); m_driftThreshold->setValue(2.0); m_driftThreshold->setSuffix(" %");
  m_dotSpacing = new QSpinBox(this); m_dotSpacing->setRange(8, 256); m_dotSpacing->setValue(48);

  optGrid->addWidget(makeFormLabel("Pattern settle (ms)", grpOpts), optRow, 0);
  optGrid->addWidget(m_settleMs, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Min contrast", grpOpts), optRow, 0);
  optGrid->addWidget(m_minContrast, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Bit confidence", grpOpts), optRow, 0);
  optGrid->addWidget(m_bitConfidence, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Gain min", grpOpts), optRow, 0);
  optGrid->addWidget(m_gainMin, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Gain max", grpOpts), optRow, 0);
  optGrid->addWidget(m_gainMax, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Drop frames (after pattern)", grpOpts), optRow, 0);
  optGrid->addWidget(m_dropFrames, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Drift baseline size", grpOpts), optRow, 0);
  optGrid->addWidget(m_baselineSize, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Drift threshold", grpOpts), optRow, 0);
  optGrid->addWidget(m_driftThreshold, optRow, 1);
  ++optRow;
  optGrid->addWidget(makeFormLabel("Dot spacing (px)", grpOpts), optRow, 0);
  optGrid->addWidget(m_dotSpacing, optRow, 1);
  ++optRow;

  m_multiplexMode = new QComboBox(this);
  m_multiplexMode->addItem("Sequential (per projector)", (int)MultiplexMode::Sequential);
  m_multiplexMode->addItem("RGB multiplex (<=3 projectors)", (int)MultiplexMode::RgbChannels);
  m_multiplexMode->addItem("Time-slice batches (groups of 3)", (int)MultiplexMode::TimeSlice);
  optGrid->addWidget(makeFormLabel("Multiplex mode", grpOpts), optRow, 0);
  optGrid->addWidget(m_multiplexMode, optRow, 1);
  ++optRow;

  m_fillMode = new QComboBox(this);
#if CIR_CALIB_HAS_OPENCV
  m_fillMode->addItem("Inpaint (fast)", (int)cir::calib::HoleFillMode::Inpaint);
  m_fillMode->addItem("Guided filter (edge-aware)", (int)cir::calib::HoleFillMode::GuidedFilter);
  m_fillMode->addItem("Joint bilateral upsample", (int)cir::calib::HoleFillMode::JointBilateral);
#else
  m_fillMode->addItem("Inpaint (fast)", 0);
  m_fillMode->addItem("Guided filter (edge-aware)", 1);
  m_fillMode->addItem("Joint bilateral upsample", 2);
#endif
  optGrid->addWidget(makeFormLabel("UV hole filling", grpOpts), optRow, 0);
  optGrid->addWidget(m_fillMode, optRow, 1);
  ++optRow;

  m_inpaintRadius = new QSpinBox(this); m_inpaintRadius->setRange(1, 15); m_inpaintRadius->setValue(3);
  optGrid->addWidget(makeFormLabel("Inpaint radius", grpOpts), optRow, 0);
  optGrid->addWidget(m_inpaintRadius, optRow, 1);
  ++optRow;

  auto guidedRow = new QWidget(grpOpts);
  auto guidedLayout = new QHBoxLayout(guidedRow);
  guidedLayout->setContentsMargins(0, 0, 0, 0);
  guidedLayout->setSpacing(6);
  m_guidedRadius = new QSpinBox(this); m_guidedRadius->setRange(1, 63); m_guidedRadius->setValue(8);
  m_guidedEps = new QDoubleSpinBox(this); m_guidedEps->setRange(0.000001, 0.1); m_guidedEps->setDecimals(6); m_guidedEps->setSingleStep(0.0005); m_guidedEps->setValue(0.001);
  guidedLayout->addWidget(m_guidedRadius);
  guidedLayout->addWidget(m_guidedEps);
  optGrid->addWidget(makeFormLabel("Guided radius / eps", grpOpts), optRow, 0);
  optGrid->addWidget(guidedRow, optRow, 1);
  ++optRow;

  auto jointRow = new QWidget(grpOpts);
  auto jointLayout = new QHBoxLayout(jointRow);
  jointLayout->setContentsMargins(0, 0, 0, 0);
  jointLayout->setSpacing(6);
  m_jointDiameter = new QSpinBox(this); m_jointDiameter->setRange(1, 31); m_jointDiameter->setValue(7);
  m_jointSigmaColor = new QDoubleSpinBox(this); m_jointSigmaColor->setRange(0.001, 1.0); m_jointSigmaColor->setDecimals(3); m_jointSigmaColor->setSingleStep(0.01); m_jointSigmaColor->setValue(0.08);
  m_jointSigmaSpace = new QDoubleSpinBox(this); m_jointSigmaSpace->setRange(0.5, 50.0); m_jointSigmaSpace->setSingleStep(0.5); m_jointSigmaSpace->setValue(4.0);
  jointLayout->addWidget(m_jointDiameter);
  jointLayout->addWidget(m_jointSigmaColor);
  jointLayout->addWidget(m_jointSigmaSpace);
  optGrid->addWidget(makeFormLabel("Joint bilateral (d/σc/σs)", grpOpts), optRow, 0);
  optGrid->addWidget(jointRow, optRow, 1);
  ++optRow;

  auto ransacRow = new QWidget(grpOpts);
  auto ransacLayout = new QHBoxLayout(ransacRow);
  ransacLayout->setContentsMargins(0, 0, 0, 0);
  ransacLayout->setSpacing(6);
  m_ransacCoarse = new QDoubleSpinBox(this); m_ransacCoarse->setRange(0.1, 20.0); m_ransacCoarse->setSingleStep(0.1); m_ransacCoarse->setValue(3.0);
  m_ransacTight = new QDoubleSpinBox(this); m_ransacTight->setRange(0.1, 20.0); m_ransacTight->setSingleStep(0.1); m_ransacTight->setValue(1.5);
  ransacLayout->addWidget(m_ransacCoarse);
  ransacLayout->addWidget(m_ransacTight);
  optGrid->addWidget(makeFormLabel("RANSAC coarse / fine (px)", grpOpts), optRow, 0);
  optGrid->addWidget(ransacRow, optRow, 1);
  ++optRow;

  auto spatialRow = new QWidget(grpOpts);
  auto spatialLayout = new QHBoxLayout(spatialRow);
  spatialLayout->setContentsMargins(0, 0, 0, 0);
  spatialLayout->setSpacing(6);
  m_spatialTol = new QDoubleSpinBox(this); m_spatialTol->setRange(0.1, 20.0); m_spatialTol->setSingleStep(0.1); m_spatialTol->setValue(3.0);
  m_spatialMedian = new QSpinBox(this); m_spatialMedian->setRange(3, 21); m_spatialMedian->setSingleStep(2); m_spatialMedian->setValue(3);
  spatialLayout->addWidget(m_spatialTol);
  spatialLayout->addWidget(m_spatialMedian);
  optGrid->addWidget(makeFormLabel("Spatial tol / median", grpOpts), optRow, 0);
  optGrid->addWidget(spatialRow, optRow, 1);
  ++optRow;

  main->addWidget(grpOpts);


// Channels selection
auto grpCh = new QGroupBox("Channels to Calibrate", this);
auto chLayout = new QVBoxLayout(grpCh);
m_channelList = new QListWidget(this);
m_channelList->setSelectionMode(QAbstractItemView::NoSelection);
m_channelList->setMinimumHeight(120);
chLayout->addWidget(m_channelList);
main->addWidget(grpCh);


  
auto rowAuto = new QHBoxLayout();
m_btnAuto = new QPushButton("Auto Calibrate (Structured Light)", this);
m_btnDrift = new QPushButton("Quick Drift Check", this);
m_btnAutoRecal = new QPushButton("Auto Re-Calibrate", this);
m_btnCancel = new QPushButton("Abort", this);
rowAuto->addWidget(m_btnAuto);
rowAuto->addWidget(m_btnDrift);
rowAuto->addWidget(m_btnAutoRecal);
rowAuto->addWidget(m_btnCancel);
main->addLayout(rowAuto);

  m_progress = new QProgressBar(this);
  m_progress->setRange(0, 100);
  m_progress->setValue(0);
  main->addWidget(m_progress);

  m_preview = new QLabel(this);
  m_preview->setMinimumHeight(200);
  m_preview->setAlignment(Qt::AlignCenter);
  m_preview->setText("Camera preview");
  main->addWidget(m_preview);

  m_log = new QPlainTextEdit(this);
  m_log->setReadOnly(true);
  m_log->setMinimumHeight(160);
  main->addWidget(m_log);

  m_previewTimer = new QTimer(this);
  connect(m_previewTimer, &QTimer::timeout, this, &StructuredLightWidget::onPreviewTick);
  m_previewTimer->start(100);

  connect(m_btnStart, &QPushButton::clicked, this, &StructuredLightWidget::onStartCamera);
  connect(m_btnStop, &QPushButton::clicked, this, &StructuredLightWidget::onStopCamera);
  connect(m_btnAuto, &QPushButton::clicked, this, &StructuredLightWidget::onAutoCalibrate);
  connect(m_btnDrift, &QPushButton::clicked, this, &StructuredLightWidget::onDriftCheck);
  connect(m_btnAutoRecal, &QPushButton::clicked, this, &StructuredLightWidget::onAutoRecalibrate);
  connect(m_btnCancel, &QPushButton::clicked, this, &StructuredLightWidget::onCancel);

#if !CIR_CALIB_HAS_OPENCV
  logLine("WARNING: OpenCV not found. Structured light decoding is disabled.");
#endif
}

StructuredLightWidget::~StructuredLightWidget() {
  onCancel();
  if (m_worker.joinable()) m_worker.join();
  closePatternWindows();
  onStopCamera();
}

void StructuredLightWidget::setProject(const cir::Project& p, const std::vector<cir::Mesh>& meshes) {
  if (m_running.load()) {
    logLine("Project update ignored while structured-light job is running. Abort the job first.");
    return;
  }

  m_project = p;
  m_meshes = meshes;

  // Rebuild channel selection list
  if (m_channelList) {
    m_channelList->clear();
    for (size_t i=0; i<m_project.channels.size(); ++i) {
      const auto& ch = m_project.channels[i];
      const QString label = QString("%1  (screen=%2  %3x%4)")
        .arg(QString::fromStdString(ch.id))
        .arg(ch.output.screen_index)
        .arg(ch.output.width)
        .arg(ch.output.height);
      auto* item = new QListWidgetItem(label, m_channelList);
      item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
      item->setCheckState(Qt::Checked);
      item->setData(Qt::UserRole, (int)i);
    }
  }

  closePatternWindows();
}

void StructuredLightWidget::setProjectDir(const std::filesystem::path& dir) {
  if (m_running.load()) {
    logLine("Ignoring project directory change while a job is running.");
    return;
  }
  m_projectDir = dir;
}

void StructuredLightWidget::logLine(const QString& s) {
  const QString ts = QDateTime::currentDateTime().toString("hh:mm:ss");
  m_log->appendPlainText(QString("[%1] %2").arg(ts, s));
}

StructuredLightWidget::CalibrationRunOptions StructuredLightWidget::captureCalibrationOptions() const {
  CalibrationRunOptions out;
  if (m_settleMs) out.settleMs = m_settleMs->value();
  if (m_dropFrames) out.dropFrames = m_dropFrames->value();
  if (m_multiplexMode) out.multiplexMode = m_multiplexMode->currentData().toInt();
  if (m_minContrast) out.minContrast = (float)m_minContrast->value();
  if (m_bitConfidence) out.bitConfidence = (float)m_bitConfidence->value();
  if (m_gainMin) out.gainMin = (float)m_gainMin->value();
  if (m_gainMax) out.gainMax = (float)m_gainMax->value();
  if (m_fillMode) out.fillMode = m_fillMode->currentData().toInt();
  if (m_inpaintRadius) out.inpaintRadius = m_inpaintRadius->value();
  if (m_guidedRadius) out.guidedRadius = m_guidedRadius->value();
  if (m_guidedEps) out.guidedEps = (float)m_guidedEps->value();
  if (m_jointDiameter) out.jointDiameter = m_jointDiameter->value();
  if (m_jointSigmaColor) out.jointSigmaColor = (float)m_jointSigmaColor->value();
  if (m_jointSigmaSpace) out.jointSigmaSpace = (float)m_jointSigmaSpace->value();
  if (m_ransacCoarse) out.ransacCoarse = (float)m_ransacCoarse->value();
  if (m_ransacTight) out.ransacTight = (float)m_ransacTight->value();
  if (m_spatialTol) out.spatialTol = (float)m_spatialTol->value();
  if (m_spatialMedian) out.spatialMedian = m_spatialMedian->value();
  if (m_baselineSize) out.baselineSize = m_baselineSize->value();
  if (m_driftThreshold) out.driftThreshold = (float)m_driftThreshold->value();
  if (m_dotSpacing) out.dotSpacing = m_dotSpacing->value();
  return out;
}

StructuredLightWidget::DriftRunOptions StructuredLightWidget::captureDriftOptions() const {
  DriftRunOptions out;
  if (m_settleMs) out.settleMs = m_settleMs->value();
  if (m_dropFrames) out.dropFrames = m_dropFrames->value();
  if (m_baselineSize) out.baselineSize = m_baselineSize->value();
  if (m_driftThreshold) out.driftThreshold = (float)m_driftThreshold->value();
  if (m_dotSpacing) out.dotSpacing = m_dotSpacing->value();
  return out;
}

bool StructuredLightWidget::ensureCameraRunning() {
  if (m_cam.IsRunning()) return true;

  cir::video::SourceConfig cfg;
  cfg.prefer_nvidia = true;
  cfg.width = m_camW->value();
  cfg.height = m_camH->value();
  cfg.fps = m_camFps->value();

  const QString kind = m_srcCombo->currentText();
  const QString uri = m_uri->text();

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
    cfg.custom_pipeline = m_customPipeline->text().toStdString();
  }

  std::string err;
  const std::string pipeline = cir::video::BuildPipeline(cfg);
  if (!m_cam.Start(pipeline, &err)) {
    logLine(QString("Camera start failed: %1").arg(QString::fromStdString(err)));
    return false;
  }
  logLine("Camera started.");
  return true;
}

std::vector<int> StructuredLightWidget::selectedChannelIndices() const {
  std::vector<int> out;
  if (!m_channelList || m_channelList->count() == 0) {
    out.reserve(m_project.channels.size());
    for (size_t i=0;i<m_project.channels.size();++i) out.push_back((int)i);
    return out;
  }

  for (int r=0; r<m_channelList->count(); ++r) {
    auto* it = m_channelList->item(r);
    if (!it) continue;
    if (it->checkState() != Qt::Checked) continue;
    bool ok = false;
    const int idx = it->data(Qt::UserRole).toInt(&ok);
    if (ok) out.push_back(idx);
  }

  // Avoid accidental "no selection" -> calibrate none.
  if (out.empty()) {
    out.reserve(m_project.channels.size());
    for (size_t i=0;i<m_project.channels.size();++i) out.push_back((int)i);
  }
  return out;
}



void StructuredLightWidget::onStartCamera() {
  ensureCameraRunning();
}

void StructuredLightWidget::onStopCamera() {
  if (m_running.load()) {
    logLine("Stop camera is disabled while calibration/drift job is running.");
    return;
  }
  if (m_cam.IsRunning()) {
    m_cam.Stop();
    logLine("Camera stopped.");
  }
}

void StructuredLightWidget::onCancel() {
  m_cancel.store(true);
}

void StructuredLightWidget::onPreviewTick() {
  if (!m_cam.IsRunning()) return;
  auto f = m_cam.LatestFrame();
  if (!f) return;

  QImage img;
  if (f->format == cir::video::VideoPixelFormat::RGBA16 && !f->rgba16.empty()) {
    QImage img16((const uchar*)f->rgba16.data(), f->width, f->height, f->bytes_per_row, QImage::Format_RGBA64);
    img = img16.convertToFormat(QImage::Format_RGBA8888);
  } else {
    img = QImage(f->rgba.data(), f->width, f->height, f->bytes_per_row, QImage::Format_RGBA8888);
  }
  QPixmap pm = QPixmap::fromImage(img.copy()).scaled(m_preview->size(), Qt::KeepAspectRatio);
  m_preview->setPixmap(pm);
}

void StructuredLightWidget::ensurePatternWindows() {
  if (m_project.channels.empty()) return;
  if (!m_windows.empty() && m_windows.size() != m_project.channels.size()) {
    closePatternWindows();
  }
  if (!m_windows.empty()) return;

  m_windows.reserve(m_project.channels.size());
  for (size_t i=0;i<m_project.channels.size();++i) {
    auto* w = new PatternWindow(nullptr);
    int screenIndex = m_project.channels[i].output.screen_index;
    w->bindToScreenIndex(screenIndex);
    w->show();
    m_windows.push_back(w);
  }
  showAllBlack();
}

void StructuredLightWidget::closePatternWindows() {
  for (auto* w : m_windows) {
    if (!w) continue;
    w->hide();
    w->close();
    delete w;
  }
  m_windows.clear();
}

void StructuredLightWidget::showAllBlack() {
  for (size_t i=0;i<m_windows.size();++i) {
    const auto& ch = m_project.channels[i];
    QImage blk = makeSolidImage(ch.output.width, ch.output.height, Qt::black);
    m_windows[i]->setPatternImage(blk);
  }
}

void StructuredLightWidget::showPattern(int channelIdx, const QImage& img) {
  // Other channels -> black
  for (size_t i=0;i<m_windows.size();++i) {
    if ((int)i == channelIdx) continue;
    const auto& ch = m_project.channels[i];
    QImage blk = makeSolidImage(ch.output.width, ch.output.height, Qt::black);
    m_windows[i]->setPatternImage(blk);
  }
  if (channelIdx >=0 && channelIdx < (int)m_windows.size()) {
    m_windows[(size_t)channelIdx]->setPatternImage(img);
  }
}

void StructuredLightWidget::showPatterns(const std::vector<QImage>& images) {
  if (m_windows.empty()) return;
  for (size_t i=0;i<m_windows.size();++i) {
    const auto& ch = m_project.channels[i];
    QImage pat;
    if (i < images.size() && !images[i].isNull()) pat = images[i];
    else pat = makeSolidImage(ch.output.width, ch.output.height, Qt::black);
    m_windows[i]->setPatternImage(pat);
  }
}

void StructuredLightWidget::onAutoCalibrate() {
  if (m_running.load()) {
    logLine("Already running.");
    return;
  }
#if !CIR_CALIB_HAS_OPENCV
  logLine("OpenCV is required for structured light decode. Build with OpenCV.");
  return;
#else
  if (!m_projectDir.has_value()) {
    logLine("ProjectDir is not set. Save/open a project first.");
    return;
  }
  if (m_project.channels.empty()) {
    logLine("No channels in project.");
    return;
  }
  if (!ensureCameraRunning()) return;

  ensurePatternWindows();

  m_cancel.store(false);
  m_running.store(true);
  m_progress->setValue(0);

  // Join previous if any.
  if (m_worker.joinable()) m_worker.join();
  const std::vector<int> indices = selectedChannelIndices();
  const CalibrationRunOptions options = captureCalibrationOptions();
  m_worker = std::thread([this, indices, options]() { runCalibrationWorker(indices, options); });
#endif
}
void StructuredLightWidget::onDriftCheck() {
  if (m_running.load()) {
    logLine("Busy. Please wait/cancel current job.");
    return;
  }
#if !CIR_CALIB_HAS_OPENCV
  logLine("OpenCV is required for drift detection. Build with OpenCV.");
  return;
#else
  if (!m_projectDir.has_value()) {
    logLine("ProjectDir is not set. Save/open a project first.");
    return;
  }
  if (m_project.channels.empty()) {
    logLine("No channels in project.");
    return;
  }
  if (!ensureCameraRunning()) return;

  ensurePatternWindows();

  m_cancel.store(false);
  m_running.store(true);
  m_progress->setValue(0);

  if (m_worker.joinable()) m_worker.join();
  const std::vector<int> indices = selectedChannelIndices();
  const DriftRunOptions driftOptions = captureDriftOptions();
  const CalibrationRunOptions recalibOptions = captureCalibrationOptions();
  m_worker = std::thread([this, indices, driftOptions, recalibOptions]() {
    runDriftWorker(indices, false, driftOptions, recalibOptions);
  });
#endif
}

void StructuredLightWidget::onAutoRecalibrate() {
  if (m_running.load()) {
    logLine("Busy. Please wait/cancel current job.");
    return;
  }
#if !CIR_CALIB_HAS_OPENCV
  logLine("OpenCV is required for drift detection. Build with OpenCV.");
  return;
#else
  if (!m_projectDir.has_value()) {
    logLine("ProjectDir is not set. Save/open a project first.");
    return;
  }
  if (m_project.channels.empty()) {
    logLine("No channels in project.");
    return;
  }
  if (!ensureCameraRunning()) return;

  ensurePatternWindows();

  m_cancel.store(false);
  m_running.store(true);
  m_progress->setValue(0);

  if (m_worker.joinable()) m_worker.join();
  const std::vector<int> indices = selectedChannelIndices();
  const DriftRunOptions driftOptions = captureDriftOptions();
  const CalibrationRunOptions recalibOptions = captureCalibrationOptions();
  m_worker = std::thread([this, indices, driftOptions, recalibOptions]() {
    runDriftWorker(indices, true, driftOptions, recalibOptions);
  });
#endif
}



#if CIR_CALIB_HAS_OPENCV

// Blocking capture of one frame after setting a pattern.
// - patternSetFn must be invoked on UI thread.
// - returns RGBA (CV_8UC4) and Gray (CV_8UC1).
StructuredLightWidget::Captured StructuredLightWidget::captureAfterPattern(
  int channelIdx,
  const QImage& patternImg,
  int settleMs,
  int dropFrames
) {
  std::vector<QImage> imgs(m_windows.size());
  for (size_t i=0; i<imgs.size(); ++i) {
    const auto& ch = m_project.channels[i];
    imgs[i] = makeSolidImage(ch.output.width, ch.output.height, Qt::black);
  }
  if (channelIdx >= 0 && channelIdx < (int)imgs.size()) {
    imgs[(size_t)channelIdx] = patternImg;
  }
  return captureAfterPatternSet(imgs, settleMs, dropFrames);
}

StructuredLightWidget::Captured StructuredLightWidget::captureAfterPatternSet(
  const std::vector<QImage>& patternImgs,
  int settleMs,
  int dropFrames
) {
  // Set patterns on UI thread and block until applied.
  QMetaObject::invokeMethod(this, [this, patternImgs]() {
    showPatterns(patternImgs);
  }, Qt::BlockingQueuedConnection);

  // Wait for settle
  std::this_thread::sleep_for(std::chrono::milliseconds(settleMs));

  // Wait for at least one new frame after the pattern change.
  // We also drop a few frames to avoid capturing a stale exposure.
  const uint64_t startCount = m_cam.FramesReceived();
  const uint64_t targetCount = startCount + 1 + (uint64_t)std::max(0, dropFrames);
  const auto startFrame = m_cam.LatestFrame();
  const uint64_t startPts = startFrame ? startFrame->pts_ns : 0;
  auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(800);
  while (!m_cancel.load() && std::chrono::steady_clock::now() < deadline) {
    const uint64_t c = m_cam.FramesReceived();
    if (c >= targetCount) {
      auto lf = m_cam.LatestFrame();
      if (!lf || startPts == 0 || lf->pts_ns != startPts) break;
    }
    std::this_thread::sleep_for(std::chrono::milliseconds(5));
  }

  auto f = m_cam.LatestFrame();
  if (!f) return {};

  Captured out;
  out.rgba = frameToMatRGBA(f);
  out.gray = toGrayU8(out.rgba);
  return out;
}

static cir::Mesh makeMeshFromProjToCanvasUV(
  const cv::Mat& projToCanvasUV, // CV_32FC2
  int gridW,
  int gridH
) {
  cir::Mesh mesh;
  mesh.grid_w = gridW;
  mesh.grid_h = gridH;
  mesh.vertices.resize((size_t)gridW * (size_t)gridH);

  for (int y=0;y<gridH;++y) {
    for (int x=0;x<gridW;++x) {
      const float s = (gridW <= 1) ? 0.0f : (float)x / (float)(gridW - 1);
      const float t = (gridH <= 1) ? 0.0f : (float)y / (float)(gridH - 1);

      cv::Vec2f uv = sampleUVMap(projToCanvasUV, s, t);

      cir::MeshVertex v{};
      v.pos_x = 2.0f*s - 1.0f;
      v.pos_y = 1.0f - 2.0f*t;
      v.u = uv[0];
      v.v = uv[1];

      mesh.vertices[(size_t)y*(size_t)gridW + (size_t)x] = v;
    }
  }
  return mesh;
}

// Resample a camera-space 16-bit weight/gain map to projector space using projToCanvasUV.
static cv::Mat resampleCameraU16ToProjectorU16(
  const cv::Mat& camU16,          // CV_16U in camera/canvas space
  const cv::Mat& projToCanvasUV,  // CV_32FC2 in projector space
  int projW,
  int projH
) {
  cv::Mat out(projH, projW, CV_16U, cv::Scalar(0));
  if (projW <= 0 || projH <= 0 || camU16.empty()) return out;
  for (int y=0;y<projH;++y) {
    uint16_t* o = out.ptr<uint16_t>(y);
    for (int x=0;x<projW;++x) {
      const float u = (projW <= 1) ? 0.0f : (float)x / (float)(projW - 1);
      const float v = (projH <= 1) ? 0.0f : (float)y / (float)(projH - 1);
      cv::Vec2f cuv = sampleUVMap(projToCanvasUV, u, v);
      o[x] = sampleU16Bilinear(camU16, cuv[0], cuv[1]);
    }
  }
  return out;
}

static cv::Mat resampleCameraMaskToProjector8(
  const cv::Mat& camU16,          // CV_16U
  const cv::Mat& projToCanvasUV,  // CV_32FC2
  int projW,
  int projH
) {
  cv::Mat u16 = resampleCameraU16ToProjectorU16(camU16, projToCanvasUV, projW, projH);
  cv::Mat u8(projH, projW, CV_8U, cv::Scalar(0));
  for (int y=0;y<projH;++y) {
    const uint16_t* p = u16.ptr<uint16_t>(y);
    uint8_t* o = u8.ptr<uint8_t>(y);
    for (int x=0;x<projW;++x) o[x] = (uint8_t)(p[x] >> 8);
  }
  return u8;
}

#endif // CIR_CALIB_HAS_OPENCV

void StructuredLightWidget::runCalibrationWorker(std::vector<int> indices, CalibrationRunOptions options) {
#if !CIR_CALIB_HAS_OPENCV
  m_running.store(false);
  return;
#else
  auto safeLog = [this](const QString& s) {
    QMetaObject::invokeMethod(this, [this,s](){ logLine(s); }, Qt::QueuedConnection);
  };
  auto setProg = [this](int v) {
    QMetaObject::invokeMethod(this, [this,v](){ m_progress->setValue(v); }, Qt::QueuedConnection);
  };

  try {
    const auto tTotalStart = SteadyClock::now();
    auto logProfile = [&](const QString& stage, const SteadyClock::time_point& t0) {
      safeLog(QString("PROFILE[SL] %1: %2 ms").arg(stage).arg(elapsedMsSince(t0)));
    };

    safeLog("Structured light: begin");

    const int N = (int)m_project.channels.size();
    if (N <= 0) {
      safeLog("Structured light aborted: no channels.");
      m_running.store(false);
      return;
    }

    std::vector<cir::calib::DecodedMap> decoded(N);
    std::vector<cv::Mat> projToCanvasUV(N); // CV_32FC2 per projector
    std::vector<cv::Mat> covMasks(N);       // camera space CV_8U
    std::vector<cv::Mat> whiteGray(N);      // camera space CV_8U
    std::vector<cv::Mat> colorR(N), colorG(N), colorB(N); // camera space RGBA
    std::vector<cv::Mat> driftBaseline(N);  // downsampled binary baseline for drift (CV_8U)
    std::vector<cv::Mat> blackFrames(N), whiteFrames(N);
    std::vector<std::vector<cv::Mat>> xOn(N), xOff(N), yOn(N), yOff(N);

    cir::calib::DecodeOptions dopt;
    dopt.min_contrast = options.minContrast;
    dopt.bit_confidence = options.bitConfidence;
    dopt.median_filter = true;

    cir::calib::UvBuildOptions uvOpt;
    uvOpt.fill_mode = (cir::calib::HoleFillMode)options.fillMode;
    uvOpt.inpaint_radius = options.inpaintRadius;
    uvOpt.guided_radius = options.guidedRadius;
    uvOpt.guided_eps = options.guidedEps;
    uvOpt.joint_diameter = options.jointDiameter;
    uvOpt.joint_sigma_color = options.jointSigmaColor;
    uvOpt.joint_sigma_space = options.jointSigmaSpace;
    uvOpt.ransac_reproj_thresh = options.ransacCoarse;
    uvOpt.ransac_refine_thresh = options.ransacTight;
    uvOpt.spatial_consistency_px = options.spatialTol;
    uvOpt.spatial_median_ksize = options.spatialMedian;

    const int settleMs = options.settleMs;
    const int dropFrames = std::max(0, options.dropFrames);
    std::vector<QImage> blackPatternSet;
    std::vector<QImage> whitePatternSet;
    std::array<std::vector<QImage>, 3> colorPatternSet;
    blackPatternSet.reserve((size_t)N);
    whitePatternSet.reserve((size_t)N);
    for (auto& v : colorPatternSet) v.reserve((size_t)N);
    for (const auto& ch : m_project.channels) {
      const int w = ch.output.width;
      const int h = ch.output.height;
      blackPatternSet.push_back(makeSolidImage(w, h, Qt::black));
      whitePatternSet.push_back(makeSolidImage(w, h, Qt::white));
      colorPatternSet[0].push_back(makeSolidImage(w, h, QColor(255, 0, 0)));
      colorPatternSet[1].push_back(makeSolidImage(w, h, QColor(0, 255, 0)));
      colorPatternSet[2].push_back(makeSolidImage(w, h, QColor(0, 0, 255)));
    }

    auto captureSinglePattern = [&](int channelIdx, const QImage& patternImg) -> Captured {
      std::vector<QImage> patterns = blackPatternSet;
      if (channelIdx >= 0 && channelIdx < (int)patterns.size()) {
        patterns[(size_t)channelIdx] = patternImg;
      }
      return captureAfterPatternSet(patterns, settleMs, dropFrames);
    };

    std::vector<int> sel = std::move(indices);
    if (sel.empty()) {
      sel.reserve((size_t)N);
      for (int i=0;i<N;++i) sel.push_back(i);
    }
    sel.erase(std::remove_if(sel.begin(), sel.end(), [N](int i) { return i < 0 || i >= N; }), sel.end());
    if (sel.empty()) {
      safeLog("Structured light aborted: no valid channel selection.");
      m_running.store(false);
      return;
    }
    const int S = (int)sel.size();

    const MultiplexMode muxMode = (MultiplexMode)options.multiplexMode;

    auto captureColorFrames = [&](int idx) {
      Captured capR = captureSinglePattern(idx, colorPatternSet[0][(size_t)idx]);
      Captured capG = captureSinglePattern(idx, colorPatternSet[1][(size_t)idx]);
      Captured capB = captureSinglePattern(idx, colorPatternSet[2][(size_t)idx]);
      colorR[idx] = capR.rgba;
      colorG[idx] = capG.rgba;
      colorB[idx] = capB.rgba;
    };

    auto captureDriftBaseline = [&](int idx, int projW, int projH) {
      cir::calib::DriftDetectOptions dop;
      dop.baseline_size = options.baselineSize;
      dop.use_otsu = true;

      cv::Mat dotP = makeDotPatternMat(projW, projH, options.dotSpacing);
      Captured capDot = captureSinglePattern(idx, matGrayToQImage(dotP));
      if (!capDot.gray.empty()) {
        try {
          driftBaseline[idx] = cir::calib::ComputeDriftBaselineBinary(capDot.gray, dop);
        } catch (...) {
          // Ignore baseline extraction failures.
        }
      }
    };

    auto decodeAndBuild = [&](int idx, const cv::Mat& guide) -> bool {
      if (guide.empty()) {
        safeLog(QString("Channel %1: guide frame is empty; decode skipped.").arg(QString::fromStdString(m_project.channels[idx].id)));
        return false;
      }
      const auto& ch = m_project.channels[idx];
      const int projW = ch.output.width;
      const int projH = ch.output.height;
      try {
        decoded[idx] = cir::calib::DecodeGrayCode(xOn[idx], xOff[idx], yOn[idx], yOff[idx],
                                                 blackFrames[idx], whiteFrames[idx],
                                                 projW, projH, dopt);
        covMasks[idx] = decoded[idx].valid.clone();
        whiteGray[idx] = guide.clone();
        const int camW = guide.cols;
        const int camH = guide.rows;
        projToCanvasUV[idx] = cir::calib::BuildProjToCanvasUV(projW, projH, decoded[idx], camW, camH, guide, uvOpt);
      } catch (const std::exception& e) {
        safeLog(QString("Channel %1: decode/build failed (%2).").arg(QString::fromStdString(ch.id)).arg(e.what()));
        return false;
      } catch (...) {
        safeLog(QString("Channel %1: decode/build failed (unknown error).").arg(QString::fromStdString(ch.id)));
        return false;
      }
      if (projToCanvasUV[idx].empty()) {
        safeLog(QString("Channel %1: UV map generation failed.").arg(QString::fromStdString(ch.id)));
        return false;
      }
      safeLog(QString("Channel %1: decoded OK.").arg(QString::fromStdString(ch.id)));
      return true;
    };

    auto captureSequential = [&](int si, int idx) -> bool {
      const auto& ch = m_project.channels[idx];
      safeLog(QString("Channel %1: capture patterns").arg(QString::fromStdString(ch.id)));
      const int projW = ch.output.width;
      const int projH = ch.output.height;
      const int bx = cir::calib::GrayBitsFor(projW);
      const int by = cir::calib::GrayBitsFor(projH);

      Captured capBlack = captureSinglePattern(idx, blackPatternSet[(size_t)idx]);
      Captured capWhite = captureSinglePattern(idx, whitePatternSet[(size_t)idx]);
      if (capBlack.gray.empty() || capWhite.gray.empty()) {
        safeLog("Capture failed (black/white).");
        return false;
      }
      blackFrames[idx] = capBlack.gray;
      whiteFrames[idx] = capWhite.gray;

      xOn[idx].clear(); xOff[idx].clear(); yOn[idx].clear(); yOff[idx].clear();
      xOn[idx].reserve(bx); xOff[idx].reserve(bx);
      yOn[idx].reserve(by); yOff[idx].reserve(by);

      const float totalSteps = (float)(bx + by + 6);

      for (int b=0;b<bx && !m_cancel.load(); ++b) {
        cv::Mat pOn = cir::calib::MakeGrayCodePatternX(projW, projH, b, false);
        cv::Mat pOff = cir::calib::MakeGrayCodePatternX(projW, projH, b, true);
        Captured on = captureSinglePattern(idx, matGrayToQImage(pOn));
        Captured off = captureSinglePattern(idx, matGrayToQImage(pOff));
        if (on.gray.empty() || off.gray.empty()) {
          safeLog(QString("Channel %1: X-bit capture failed at bit %2.").arg(QString::fromStdString(ch.id)).arg(b));
          return false;
        }
        xOn[idx].push_back(on.gray);
        xOff[idx].push_back(off.gray);
        setProg((int)((float)si / (float)S * 70.0f + (float)b / totalSteps / (float)S * 70.0f));
      }
      for (int b=0;b<by && !m_cancel.load(); ++b) {
        cv::Mat pOn = cir::calib::MakeGrayCodePatternY(projW, projH, b, false);
        cv::Mat pOff = cir::calib::MakeGrayCodePatternY(projW, projH, b, true);
        Captured on = captureSinglePattern(idx, matGrayToQImage(pOn));
        Captured off = captureSinglePattern(idx, matGrayToQImage(pOff));
        if (on.gray.empty() || off.gray.empty()) {
          safeLog(QString("Channel %1: Y-bit capture failed at bit %2.").arg(QString::fromStdString(ch.id)).arg(b));
          return false;
        }
        yOn[idx].push_back(on.gray);
        yOff[idx].push_back(off.gray);
        setProg((int)((float)si / (float)S * 70.0f + (float)(bx + b) / totalSteps / (float)S * 70.0f));
      }

      if (m_cancel.load()) return false;
      if (!decodeAndBuild(idx, capWhite.gray)) return false;

      captureColorFrames(idx);
      captureDriftBaseline(idx, projW, projH);
      return true;
    };

    auto captureRgbGroup = [&](int siStart, const std::vector<int>& group) -> bool {
      if (group.empty()) return true;
      const int groupSize = (int)group.size();
      if (groupSize > 3) return false;

      const auto& ch0 = m_project.channels[group[0]];
      const int projW = ch0.output.width;
      const int projH = ch0.output.height;
      const int bx = cir::calib::GrayBitsFor(projW);
      const int by = cir::calib::GrayBitsFor(projH);

      for (int k=1; k<groupSize; ++k) {
        const auto& chk = m_project.channels[group[k]];
        if (chk.output.width != projW || chk.output.height != projH) {
          safeLog("Multiplex fallback: projector resolutions differ. Using sequential for this batch.");
          return false;
        }
      }

      for (int k=0; k<groupSize && !m_cancel.load(); ++k) {
        const int idx = group[k];
        Captured capBlack = captureSinglePattern(idx, blackPatternSet[(size_t)idx]);
        Captured capWhite = captureSinglePattern(idx, whitePatternSet[(size_t)idx]);
        if (capBlack.gray.empty() || capWhite.gray.empty()) {
          safeLog("Multiplex capture failed (black/white).");
          return false;
        }
        blackFrames[idx] = capBlack.gray;
        whiteFrames[idx] = capWhite.gray;
        xOn[idx].clear(); xOff[idx].clear(); yOn[idx].clear(); yOff[idx].clear();
        xOn[idx].reserve(bx); xOff[idx].reserve(bx);
        yOn[idx].reserve(by); yOff[idx].reserve(by);
      }

      const std::array<int,3> channelMap = {0,1,2}; // R,G,B
      const float totalSteps = (float)(2*bx + 2*by);

      auto captureBit = [&](bool xAxis, int bit, bool inverted, float stepIdx) -> bool {
        std::vector<QImage> patterns = blackPatternSet;
        for (int k=0; k<groupSize; ++k) {
          const int idx = group[k];
          cv::Mat p = xAxis
            ? cir::calib::MakeGrayCodePatternX(projW, projH, bit, inverted)
            : cir::calib::MakeGrayCodePatternY(projW, projH, bit, inverted);
          patterns[(size_t)idx] = matGrayToTintedQImage(p, channelMap[k]);
        }

        Captured cap = captureAfterPatternSet(patterns, settleMs, dropFrames);
        if (cap.rgba.empty()) {
          safeLog("Multiplex capture failed (pattern frame).");
          return false;
        }
        for (int k=0; k<groupSize; ++k) {
          cv::Mat chMat;
          cv::extractChannel(cap.rgba, chMat, channelMap[k]);
          if (chMat.empty()) {
            safeLog("Multiplex capture failed (channel extraction).");
            return false;
          }
          if (xAxis) (inverted ? xOff[group[k]] : xOn[group[k]]).push_back(chMat);
          else (inverted ? yOff[group[k]] : yOn[group[k]]).push_back(chMat);
        }
        setProg((int)((float)siStart / (float)S * 70.0f + stepIdx / totalSteps / (float)S * 70.0f));
        return true;
      };

      float step = 0.0f;
      for (int b=0; b<bx && !m_cancel.load(); ++b) {
        if (!captureBit(true, b, false, step++)) return false;
        if (!captureBit(true, b, true, step++)) return false;
      }
      for (int b=0; b<by && !m_cancel.load(); ++b) {
        if (!captureBit(false, b, false, step++)) return false;
        if (!captureBit(false, b, true, step++)) return false;
      }
      if (m_cancel.load()) return false;

      for (int k=0; k<groupSize && !m_cancel.load(); ++k) {
        const int idx = group[k];
        if (!decodeAndBuild(idx, whiteFrames[idx])) return false;
        captureColorFrames(idx);
        captureDriftBaseline(idx, projW, projH);
      }
      return true;
    };

    bool captureFailure = false;
    const auto tCaptureStart = SteadyClock::now();
    for (int si=0; si<S && !m_cancel.load();) {
      if (muxMode == MultiplexMode::RgbChannels && (S - si) >= 2) {
        const int groupSize = std::min(3, S - si);
        std::vector<int> group;
        group.reserve(groupSize);
        for (int g=0; g<groupSize; ++g) group.push_back(sel[(size_t)(si+g)]);
        if (captureRgbGroup(si, group)) {
          si += groupSize;
          continue;
        }
      } else if (muxMode == MultiplexMode::TimeSlice && (S - si) >= 2) {
        const int groupSize = std::min(3, S - si);
        std::vector<int> group;
        group.reserve(groupSize);
        for (int g=0; g<groupSize; ++g) group.push_back(sel[(size_t)(si+g)]);
        if (captureRgbGroup(si, group)) {
          si += groupSize;
          continue;
        }
      }

      if (m_cancel.load()) break;
      if (!captureSequential(si, sel[(size_t)si])) {
        if (!m_cancel.load()) captureFailure = true;
        break;
      }
      ++si;
    }
    logProfile("capture+decode", tCaptureStart);

    // Reset patterns.
    QMetaObject::invokeMethod(this, [this](){ showAllBlack(); }, Qt::QueuedConnection);

    if (m_cancel.load()) {
      safeLog("Cancelled.");
      logProfile("total", tTotalStart);
      m_running.store(false);
      return;
    }
    if (captureFailure) {
      safeLog("Structured light aborted due to capture/decode failure.");
      logProfile("total", tTotalStart);
      m_running.store(false);
      return;
    }

    // Compute camera-space blend weights for all projectors.
    safeLog("Compute blend masks (camera-space) ...");
    const auto tBlendStart = SteadyClock::now();
    std::vector<cv::Mat> camWeightsU16(N);
    {
      std::vector<cv::Mat> cov;
      std::vector<int> mapIdx;
      cov.reserve(sel.size());
      mapIdx.reserve(sel.size());
      for (int i : sel) {
        if (covMasks[i].empty()) continue;
        cov.push_back(covMasks[i]);
        mapIdx.push_back(i);
      }
      if (!cov.empty()) {
        cir::calib::BlendOptions bopt;
        bopt.power = 1.0f;
        bopt.priorities.reserve(cov.size());
        for (int idx : mapIdx) {
          float p = std::max(0.0f, m_project.channels[idx].blend_gen.priority);
          bopt.priorities.push_back(p);
        }
        const auto w = cir::calib::GenerateBlendWeights(cov, bopt);
        for (size_t k=0; k<w.size() && k<mapIdx.size(); ++k) {
          camWeightsU16[mapIdx[k]] = w[k];
        }
      }
    }
    logProfile("blend", tBlendStart);

    // Compute gain maps (camera-space).
    safeLog("Compute gain maps (camera-space) ...");
    const auto tGainStart = SteadyClock::now();
    std::vector<cv::Mat> camGainU16(N);
    {
      cir::calib::GainOptions gopt;
      gopt.gain_min = options.gainMin;
      gopt.gain_max = options.gainMax;

      const int refIdx = sel[0];
      if (!whiteGray[refIdx].empty()) {
        cv::Mat refF = grayU8ToFloat01(whiteGray[refIdx]);
        for (int i : sel) {
          if (whiteGray[i].empty() || covMasks[i].empty()) continue;
          cv::Mat curF = grayU8ToFloat01(whiteGray[i]);
          camGainU16[i] = cir::calib::ComputeGainMapUNorm16(refF, curF, covMasks[i], gopt);
        }
      } else {
        safeLog("Gain map skipped: reference white frame missing.");
      }
    }
    logProfile("gain", tGainStart);

    // Color correction matrices (global 3x3, based on overlap with ref).
    safeLog("Estimate color correction matrices ...");
    const auto tColorStart = SteadyClock::now();
    const int refIdx = sel[0];
    auto hasColorFrames = [](const cv::Mat& r, const cv::Mat& g, const cv::Mat& b) {
      return !r.empty() && !g.empty() && !b.empty();
    };
    for (int idx : sel) {
      m_project.channels[idx].color.enabled = false;
    }

    if (covMasks[refIdx].empty()) {
      safeLog("Color correction skipped: reference coverage missing.");
    } else if (!hasColorFrames(colorR[refIdx], colorG[refIdx], colorB[refIdx])) {
      safeLog("Color correction skipped: reference color frames missing.");
    } else {
      for (int i : sel) {
        if (i == refIdx) continue;
        if (!hasColorFrames(colorR[i], colorG[i], colorB[i])) {
          safeLog(QString("Channel %1: missing color frames; skipped.").arg(QString::fromStdString(m_project.channels[i].id)));
          continue;
        }
        cv::Mat overlap;
        cv::bitwise_and(covMasks[refIdx], covMasks[i], overlap);
        if (overlap.empty() || cv::countNonZero(overlap) < 500) {
          safeLog(QString("Channel %1: overlap too small for color matching; skipped.").arg(QString::fromStdString(m_project.channels[i].id)));
          continue;
        }
        try {
          auto cm = cir::calib::EstimateColorCorrection(colorR[refIdx], colorG[refIdx], colorB[refIdx],
                                                        colorR[i], colorG[i], colorB[i],
                                                        overlap);
          m_project.channels[i].color.enabled = cm.enabled;
          m_project.channels[i].color.M = cm.M;
          m_project.channels[i].color.offset = cm.offset;
        } catch (const std::exception& e) {
          safeLog(QString("Channel %1: color matching failed (%2).").arg(QString::fromStdString(m_project.channels[i].id)).arg(e.what()));
        } catch (...) {
          safeLog(QString("Channel %1: color matching failed (unknown error).").arg(QString::fromStdString(m_project.channels[i].id)));
        }
      }
    }
    logProfile("color", tColorStart);

    // Write outputs per channel + generate meshes.
    safeLog("Write meshes/masks/gain maps ...");
    const auto tWriteStart = SteadyClock::now();
    std::vector<cir::Mesh> outMeshes = m_meshes;
    if (outMeshes.size() < (size_t)N) outMeshes.resize((size_t)N);

    for (int si=0; si<S && !m_cancel.load(); ++si) {
      const int i = sel[(size_t)si];
      auto& ch = m_project.channels[i];
      const int projW = ch.output.width;
      const int projH = ch.output.height;
      if (projToCanvasUV[i].empty()) {
        safeLog(QString("Channel %1: missing UV map; output files skipped.").arg(QString::fromStdString(ch.id)));
        continue;
      }

      const std::filesystem::path chanDir = (*m_projectDir) / "channels" / ch.id;
      std::filesystem::create_directories(chanDir);

      // 1) Mesh
      const int gridW = ch.mesh.grid_w > 1 ? ch.mesh.grid_w : 32;
      const int gridH = ch.mesh.grid_h > 1 ? ch.mesh.grid_h : 18;
      cir::Mesh mesh = makeMeshFromProjToCanvasUV(projToCanvasUV[i], gridW, gridH);
      const auto meshPath = chanDir / "warp_auto.cirmesh";
      cir::MeshIO::Save(meshPath, mesh);
      ch.mesh.path = (std::filesystem::path("channels") / ch.id / "warp_auto.cirmesh").string();
      outMeshes[(size_t)i] = mesh;

      // Save projector->canvas UV map for advanced tools (AI refine, debugging).
      const auto uvPath = chanDir / "uv_auto.bin";
      cir::calib::SaveUVMapF32C2(uvPath.string(), projToCanvasUV[i]);

      // 2) Blend mask (projector space, 8-bit PNG).
      cv::Mat camBlend = camWeightsU16[i];
      if (camBlend.empty()) {
        const cv::Size fallbackSize = whiteGray[i].empty() ? cv::Size(1, 1) : whiteGray[i].size();
        camBlend = cv::Mat(fallbackSize, CV_16U, cv::Scalar(0));
      }
      cv::Mat projBlendU8 = resampleCameraMaskToProjector8(camBlend, projToCanvasUV[i], projW, projH);
      const auto blendPath = chanDir / "blend_auto.png";
      cv::imwrite(blendPath.string(), projBlendU8);
      ch.blend.path = (std::filesystem::path("channels") / ch.id / "blend_auto.png").string();
      ch.blend.gamma = 1.0f;

      // 3) Gain map (projector space, 16-bit PNG).
      cv::Mat camGain = camGainU16[i];
      if (camGain.empty()) {
        const cv::Size fallbackSize = whiteGray[i].empty() ? cv::Size(1, 1) : whiteGray[i].size();
        camGain = cv::Mat(fallbackSize, CV_16U, cv::Scalar(65535));
      }
      cv::Mat projGainU16 = resampleCameraU16ToProjectorU16(camGain, projToCanvasUV[i], projW, projH);
      const auto gainPath = chanDir / "gain_auto_16.png";
      cv::imwrite(gainPath.string(), projGainU16);
      ch.photo.enabled = true;
      ch.photo.gain_path = (std::filesystem::path("channels") / ch.id / "gain_auto_16.png").string();
      ch.photo.gain_min = options.gainMin;
      ch.photo.gain_max = options.gainMax;

      // 4) Drift baseline (downsampled binary).
      ch.sl.drift_threshold = options.driftThreshold;
      if (!driftBaseline[i].empty()) {
        const auto basePath = chanDir / "sl_baseline.bin";
        cir::calib::SaveBaselineFile(basePath.string(), driftBaseline[i]);
        ch.sl.baseline_path = (std::filesystem::path("channels") / ch.id / "sl_baseline.bin").string();
      }

      setProg(70 + (int)((float)(si+1) / (float)S * 25.0f));
    }
    logProfile("write_outputs", tWriteStart);

    // Save project JSON.
    safeLog("Saving project JSON ...");
    const auto tSaveStart = SteadyClock::now();
    cir::ProjectIO::SaveToDir(*m_projectDir, m_project);
    logProfile("save_project", tSaveStart);
    setProg(100);
    safeLog("Structured light: done.");
    logProfile("total", tTotalStart);

    // Notify UI.
    const cir::Project projectSnapshot = m_project;
    QMetaObject::invokeMethod(this, [this, projectSnapshot, outMeshes]() {
      emit calibrationFinished(projectSnapshot, outMeshes);
    }, Qt::QueuedConnection);
  } catch (const std::exception& e) {
    safeLog(QString("Structured light failed: %1").arg(e.what()));
  } catch (...) {
    safeLog("Structured light failed: unknown error.");
  }

  m_running.store(false);
#endif
}



void StructuredLightWidget::runDriftWorker(std::vector<int> indices,
                                           bool autoRecalibrate,
                                           DriftRunOptions driftOptions,
                                           CalibrationRunOptions recalibOptions) {
#if !CIR_CALIB_HAS_OPENCV
  m_running.store(false);
  return;
#else
  auto safeLog = [this](const QString& s) {
    QMetaObject::invokeMethod(this, [this,s](){ logLine(s); }, Qt::QueuedConnection);
  };
  auto setProg = [this](int v) {
    QMetaObject::invokeMethod(this, [this,v](){ m_progress->setValue(v); }, Qt::QueuedConnection);
  };

  try {
    const auto tTotalStart = SteadyClock::now();
    auto logProfile = [&](const QString& stage, const SteadyClock::time_point& t0) {
      safeLog(QString("PROFILE[Drift] %1: %2 ms").arg(stage).arg(elapsedMsSince(t0)));
    };

    safeLog("Drift check: begin");

    const int N = (int)m_project.channels.size();
    std::vector<int> sel = std::move(indices);
    if (sel.empty()) {
      sel.reserve((size_t)N);
      for (int i=0;i<N;++i) sel.push_back(i);
    }
    sel.erase(std::remove_if(sel.begin(), sel.end(), [N](int i) { return i < 0 || i >= N; }), sel.end());
    if (sel.empty()) {
      safeLog("Drift check aborted: no valid channel selection.");
      m_running.store(false);
      return;
    }
    const int S = (int)sel.size();
    const int driftDropFrames = std::max(0, driftOptions.dropFrames);

    std::vector<QImage> blackPatternSet;
    blackPatternSet.reserve((size_t)N);
    for (const auto& ch : m_project.channels) {
      blackPatternSet.push_back(makeSolidImage(ch.output.width, ch.output.height, Qt::black));
    }
    auto captureSinglePattern = [&](int channelIdx, const QImage& patternImg) -> Captured {
      std::vector<QImage> patterns = blackPatternSet;
      if (channelIdx >= 0 && channelIdx < (int)patterns.size()) {
        patterns[(size_t)channelIdx] = patternImg;
      }
      return captureAfterPatternSet(patterns, driftOptions.settleMs, driftDropFrames);
    };

    cir::calib::DriftDetectOptions dop;
    dop.baseline_size = driftOptions.baselineSize;
    dop.use_otsu = true;

    std::vector<int> drifted;
    bool projectChanged = false;

    const auto tScanStart = SteadyClock::now();
    for (int si=0; si<S && !m_cancel.load(); ++si) {
      const int i = sel[(size_t)si];
      auto& ch = m_project.channels[i];
      const int projW = ch.output.width;
      const int projH = ch.output.height;

      cv::Mat dotP = makeDotPatternMat(projW, projH, driftOptions.dotSpacing);
      Captured capDot = captureSinglePattern(i, matGrayToQImage(dotP));
      if (capDot.gray.empty()) {
        safeLog(QString("Channel %1: dot capture failed.").arg(QString::fromStdString(ch.id)));
        continue;
      }

      cv::Mat curBase;
      try {
        curBase = cir::calib::ComputeDriftBaselineBinary(capDot.gray, dop);
      } catch (...) {
        safeLog(QString("Channel %1: baseline compute failed.").arg(QString::fromStdString(ch.id)));
        continue;
      }

      if (ch.sl.baseline_path.empty()) {
        ch.sl.baseline_path = (std::filesystem::path("channels") / ch.id / "sl_baseline.bin").string();
        projectChanged = true;
      }
      ch.sl.drift_threshold = driftOptions.driftThreshold;

      const std::filesystem::path baseAbs = (*m_projectDir) / ch.sl.baseline_path;
      std::filesystem::create_directories(baseAbs.parent_path());

      cv::Mat base;
      if (!cir::calib::LoadBaselineFile(baseAbs.string(), &base)) {
        if (cir::calib::SaveBaselineFile(baseAbs.string(), curBase)) {
          safeLog(QString("Channel %1: baseline created (%2x%3).")
            .arg(QString::fromStdString(ch.id))
            .arg(curBase.cols).arg(curBase.rows));
          projectChanged = true;
        } else {
          safeLog(QString("Channel %1: failed to save baseline.").arg(QString::fromStdString(ch.id)));
        }
      } else {
        const double errPct = cir::calib::DriftErrorPercent(base, curBase);
        safeLog(QString("Channel %1: drift error = %2 % (threshold=%3%).")
          .arg(QString::fromStdString(ch.id))
          .arg(errPct, 0, 'f', 2)
          .arg((double)ch.sl.drift_threshold, 0, 'f', 2));
        if (errPct > (double)ch.sl.drift_threshold) {
          drifted.push_back(i);
        }
      }

      setProg((int)((float)(si+1) / (float)S * 100.0f));
    }
    logProfile("scan", tScanStart);

    // Reset patterns.
    QMetaObject::invokeMethod(this, [this](){ showAllBlack(); }, Qt::QueuedConnection);

    if (m_cancel.load()) {
      safeLog("Drift check: cancelled.");
      logProfile("total", tTotalStart);
      m_running.store(false);
      return;
    }

    if (autoRecalibrate && !drifted.empty()) {
      safeLog(QString("Drift detected on %1 channel(s). Starting Auto Calibrate...").arg((int)drifted.size()));
      logProfile("pre_recalibrate", tTotalStart);
      setProg(0);
      runCalibrationWorker(std::move(drifted), recalibOptions);
      return; // runCalibrationWorker will set m_running=false
    }

    if (!drifted.empty()) {
      safeLog(QString("Drift detected on %1 channel(s).").arg((int)drifted.size()));
    } else {
      safeLog("No drift detected.");
    }

    if (projectChanged) {
      safeLog("Saving project JSON ...");
      const auto tSaveStart = SteadyClock::now();
      cir::ProjectIO::SaveToDir(*m_projectDir, m_project);
      logProfile("save_project", tSaveStart);
      const std::vector<cir::Mesh> outMeshes = m_meshes;
      const cir::Project projectSnapshot = m_project;
      QMetaObject::invokeMethod(this, [this, projectSnapshot, outMeshes]() {
        emit calibrationFinished(projectSnapshot, outMeshes);
      }, Qt::QueuedConnection);
    }
    logProfile("total", tTotalStart);
  } catch (const std::exception& e) {
    safeLog(QString("Drift check failed: %1").arg(e.what()));
  } catch (...) {
    safeLog("Drift check failed: unknown error.");
  }

  m_running.store(false);
#endif
}

} // namespace calib_ui
