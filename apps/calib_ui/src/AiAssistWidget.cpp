#include "AiAssistWidget.hpp"

#include <algorithm>
#include <cmath>
#include <utility>

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGroupBox>
#include <QGridLayout>
#include <QLabel>
#include <QFileDialog>
#include <QDateTime>
#include <QMessageBox>

#include <cir/MeshIO.hpp>
#include <cir/ProjectIO.hpp>
#include <cir/calib/MapIO.hpp>
#include <cir/ai/OnnxRuntimeModel.hpp>

#if CIR_HAS_OPENCV
  #include <opencv2/core.hpp>
  #include <opencv2/imgproc.hpp>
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

static cir::Mesh makeMeshFromProjToCanvasUV(
#if CIR_HAS_OPENCV
  const cv::Mat& projToCanvasUV, // CV_32FC2
#endif
  int gridW,
  int gridH
) {
  cir::Mesh mesh;
  mesh.grid_w = gridW;
  mesh.grid_h = gridH;
  mesh.vertices.resize((size_t)gridW * (size_t)gridH);

  for (int gy=0; gy<gridH; ++gy) {
    for (int gx=0; gx<gridW; ++gx) {
      const float fx = (gridW <= 1) ? 0.0f : (float)gx / (float)(gridW-1);
      const float fy = (gridH <= 1) ? 0.0f : (float)gy / (float)(gridH-1);

      cir::MeshVertex v{};
      v.pos_x = fx * 2.0f - 1.0f;  // clip-space position (canvas)
      v.pos_y = 1.0f - fy * 2.0f;

#if CIR_HAS_OPENCV
      // Sample uv map at projector pixel
      const int px = std::clamp((int)std::round(fx * (projToCanvasUV.cols-1)), 0, projToCanvasUV.cols-1);
      const int py = std::clamp((int)std::round(fy * (projToCanvasUV.rows-1)), 0, projToCanvasUV.rows-1);
      const cv::Vec2f uv = projToCanvasUV.at<cv::Vec2f>(py, px);
      v.u = uv[0];
      v.v = uv[1];
#else
      v.u = fx;
      v.v = fy;
#endif

      mesh.vertices[(size_t)gy * (size_t)gridW + (size_t)gx] = v;
    }
  }

  return mesh;
}

static std::filesystem::path resolveChannelPath(const std::filesystem::path& projectDir,
                                                const std::filesystem::path& channelDir,
                                                const std::filesystem::path& path) {
  if (path.empty()) return {};
  if (path.is_absolute()) return path;
  const std::string rel = path.generic_string();
  if (rel.rfind("channels/", 0) == 0) return projectDir / path;
  return channelDir / path;
}

static std::filesystem::path relPathForProject(const std::filesystem::path& projectDir,
                                               const std::filesystem::path& absPath,
                                               const std::filesystem::path& fallback) {
  if (absPath.empty()) return fallback;
  std::error_code ec;
  auto rel = std::filesystem::relative(absPath, projectDir, ec);
  if (!ec) return rel;
  return fallback;
}

#if CIR_HAS_OPENCV
static bool loadEdgeMap01(const std::filesystem::path& path, int H, int W, cv::Mat* out) {
  if (!out) return false;
  cv::Mat src = cv::imread(path.string(), cv::IMREAD_UNCHANGED);
  if (src.empty()) return false;
  cv::Mat gray;
  if (src.channels() == 1) {
    gray = src;
  } else if (src.channels() == 3) {
    cv::cvtColor(src, gray, cv::COLOR_BGR2GRAY);
  } else if (src.channels() == 4) {
    cv::cvtColor(src, gray, cv::COLOR_BGRA2GRAY);
  } else {
    return false;
  }

  cv::Mat f;
  if (gray.type() == CV_8U) {
    gray.convertTo(f, CV_32F, 1.0 / 255.0);
  } else if (gray.type() == CV_16U) {
    gray.convertTo(f, CV_32F, 1.0 / 65535.0);
  } else {
    gray.convertTo(f, CV_32F);
  }

  if (f.rows != H || f.cols != W) {
    cv::resize(f, f, cv::Size(W, H), 0.0, 0.0, cv::INTER_LINEAR);
  }

  *out = f;
  return true;
}
#endif

AiAssistWidget::AiAssistWidget(QWidget* parent) : QWidget(parent) {
  auto* main = new QVBoxLayout(this);

  // Channels
  auto* grpCh = new QGroupBox("Channels", this);
  auto* chL = new QVBoxLayout(grpCh);
  m_channelList = new QListWidget(this);
  m_channelList->setSelectionMode(QAbstractItemView::NoSelection);
  m_channelList->setMinimumHeight(120);
  chL->addWidget(m_channelList);
  main->addWidget(grpCh);

  // Mesh refine
  auto* grpMesh = new QGroupBox("AI Mesh Refine (Optional)", this);
  auto* gridMesh = new QGridLayout(grpMesh);
  configureGrid(gridMesh);
  int meshRow = 0;
  m_meshModelPath = new QLineEdit(this);
  m_meshModelPath->setPlaceholderText("path/to/mesh_refine.onnx");
  m_btnMeshBrowse = new QPushButton("Browse", this);
  auto* rowMeshPath = new QWidget(grpMesh);
  auto* rowMeshPathLayout = new QHBoxLayout(rowMeshPath);
  rowMeshPathLayout->setContentsMargins(0, 0, 0, 0);
  rowMeshPathLayout->setSpacing(6);
  rowMeshPathLayout->addWidget(m_meshModelPath);
  rowMeshPathLayout->addWidget(m_btnMeshBrowse);

  m_meshInputName = new QLineEdit(this);
  m_meshInputName->setText("uv_map");
  m_meshOutputName = new QLineEdit(this);
  m_meshOutputName->setText("delta_uv");
  m_meshEdgePath = new QLineEdit(this);
  m_meshEdgePath->setText("edge_auto.png");
  m_meshEdgePath->setPlaceholderText("edge map file (per-channel)");
  m_meshEdgeInputName = new QLineEdit(this);
  m_meshEdgeInputName->setText("edge_map");
  m_meshEdgeConcat = new QCheckBox("Append edge to UV input (C=3)", this);
  m_meshStrength = new QDoubleSpinBox(this);
  m_meshStrength->setRange(0.0, 1.0);
  m_meshStrength->setSingleStep(0.05);
  m_meshStrength->setValue(1.0);

  gridMesh->addWidget(makeFormLabel("Model", grpMesh), meshRow, 0);
  gridMesh->addWidget(rowMeshPath, meshRow, 1);
  ++meshRow;
  gridMesh->addWidget(makeFormLabel("Input name", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_meshInputName, meshRow, 1);
  ++meshRow;
  gridMesh->addWidget(makeFormLabel("Output name", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_meshOutputName, meshRow, 1);
  ++meshRow;
  gridMesh->addWidget(makeFormLabel("Edge map name", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_meshEdgePath, meshRow, 1);
  ++meshRow;
  gridMesh->addWidget(makeFormLabel("Edge input name", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_meshEdgeInputName, meshRow, 1);
  ++meshRow;
  gridMesh->addWidget(makeFormLabel("", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_meshEdgeConcat, meshRow, 1);
  ++meshRow;
  gridMesh->addWidget(makeFormLabel("Strength", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_meshStrength, meshRow, 1);
  ++meshRow;

  m_btnMeshRun = new QPushButton("Run Mesh Refine", this);
  gridMesh->addWidget(makeFormLabel("", grpMesh), meshRow, 0);
  gridMesh->addWidget(m_btnMeshRun, meshRow, 1);
  ++meshRow;

  main->addWidget(grpMesh);

  // Blend refine
  auto* grpBlend = new QGroupBox("AI Blend Refine (Optional)", this);
  auto* gridBlend = new QGridLayout(grpBlend);
  configureGrid(gridBlend);
  int blendRow = 0;
  m_blendModelPath = new QLineEdit(this);
  m_blendModelPath->setPlaceholderText("path/to/blend_refine.onnx");
  m_btnBlendBrowse = new QPushButton("Browse", this);
  auto* rowBlendPath = new QWidget(grpBlend);
  auto* rowBlendPathLayout = new QHBoxLayout(rowBlendPath);
  rowBlendPathLayout->setContentsMargins(0, 0, 0, 0);
  rowBlendPathLayout->setSpacing(6);
  rowBlendPathLayout->addWidget(m_blendModelPath);
  rowBlendPathLayout->addWidget(m_btnBlendBrowse);

  m_blendInputName = new QLineEdit(this);
  m_blendInputName->setText("mask");
  m_blendOutputName = new QLineEdit(this);
  m_blendOutputName->setText("mask_refined");
  m_blendOutputMode = new QComboBox(this);
  m_blendOutputMode->addItem("Refine blend mask", 0);
  m_blendOutputMode->addItem("Write confidence map (content-adaptive)", 1);
  m_blendAdaptivePath = new QLineEdit(this);
  m_blendAdaptivePath->setText("blend_confidence_ai.png");

  gridBlend->addWidget(makeFormLabel("Model", grpBlend), blendRow, 0);
  gridBlend->addWidget(rowBlendPath, blendRow, 1);
  ++blendRow;
  gridBlend->addWidget(makeFormLabel("Input name", grpBlend), blendRow, 0);
  gridBlend->addWidget(m_blendInputName, blendRow, 1);
  ++blendRow;
  gridBlend->addWidget(makeFormLabel("Output name", grpBlend), blendRow, 0);
  gridBlend->addWidget(m_blendOutputName, blendRow, 1);
  ++blendRow;
  gridBlend->addWidget(makeFormLabel("Output usage", grpBlend), blendRow, 0);
  gridBlend->addWidget(m_blendOutputMode, blendRow, 1);
  ++blendRow;
  gridBlend->addWidget(makeFormLabel("Confidence map name", grpBlend), blendRow, 0);
  gridBlend->addWidget(m_blendAdaptivePath, blendRow, 1);
  ++blendRow;

  m_btnBlendRun = new QPushButton("Run Blend Refine", this);
  gridBlend->addWidget(makeFormLabel("", grpBlend), blendRow, 0);
  gridBlend->addWidget(m_btnBlendRun, blendRow, 1);
  ++blendRow;

  main->addWidget(grpBlend);

  // Progress + cancel
  auto* row = new QHBoxLayout();
  m_progress = new QProgressBar(this);
  m_progress->setRange(0, 100);
  m_progress->setValue(0);
  m_btnCancel = new QPushButton("Cancel", this);
  row->addWidget(m_progress);
  row->addWidget(m_btnCancel);
  main->addLayout(row);

  // Log
  m_log = new QPlainTextEdit(this);
  m_log->setReadOnly(true);
  m_log->setMinimumHeight(180);
  main->addWidget(m_log);

  connect(m_btnMeshBrowse, &QPushButton::clicked, this, &AiAssistWidget::onBrowseMeshModel);
  connect(m_btnBlendBrowse, &QPushButton::clicked, this, &AiAssistWidget::onBrowseBlendModel);
  connect(m_btnMeshRun, &QPushButton::clicked, this, &AiAssistWidget::onRunMeshRefine);
  connect(m_btnBlendRun, &QPushButton::clicked, this, &AiAssistWidget::onRunBlendRefine);
  connect(m_btnCancel, &QPushButton::clicked, this, &AiAssistWidget::onCancel);
  setUiBusy(false);

#if !CIR_HAS_OPENCV
  logLine("WARNING: OpenCV not found. AI assist needs OpenCV for I/O and image ops.");
#endif
  if (!cir::ai::OnnxRuntimeModel::IsAvailable()) {
    logLine("INFO: ONNX Runtime backend not found (cir_ai built in stub mode). AI inference will be disabled.");
  }
}

AiAssistWidget::~AiAssistWidget() {
  m_cancel.store(true);
  if (m_worker.joinable()) m_worker.join();
}

void AiAssistWidget::setProject(const cir::Project& p, const std::vector<cir::Mesh>& meshes) {
  if (m_running.load()) {
    logLine("Project update ignored while AI assist job is running.");
    return;
  }

  m_project = p;
  m_meshes = meshes;

  if (m_channelList) {
    m_channelList->clear();
    for (size_t i=0; i<m_project.channels.size(); ++i) {
      const auto& ch = m_project.channels[i];
      const QString label = QString("%1  (screen=%2)").arg(QString::fromStdString(ch.id)).arg(ch.output.screen_index);
      auto* item = new QListWidgetItem(label, m_channelList);
      item->setFlags(item->flags() | Qt::ItemIsUserCheckable);
      item->setCheckState(Qt::Checked);
      item->setData(Qt::UserRole, (int)i);
    }
  }
}

void AiAssistWidget::setProjectDir(const std::filesystem::path& dir) {
  if (m_running.load()) {
    logLine("ProjectDir update ignored while AI assist job is running.");
    return;
  }
  m_projectDir = dir;
}

void AiAssistWidget::setUiBusy(bool busy) {
  const bool enabled = !busy;
  if (m_channelList) m_channelList->setEnabled(enabled);
  if (m_meshModelPath) m_meshModelPath->setEnabled(enabled);
  if (m_meshInputName) m_meshInputName->setEnabled(enabled);
  if (m_meshOutputName) m_meshOutputName->setEnabled(enabled);
  if (m_meshEdgePath) m_meshEdgePath->setEnabled(enabled);
  if (m_meshEdgeInputName) m_meshEdgeInputName->setEnabled(enabled);
  if (m_meshEdgeConcat) m_meshEdgeConcat->setEnabled(enabled);
  if (m_meshStrength) m_meshStrength->setEnabled(enabled);
  if (m_btnMeshBrowse) m_btnMeshBrowse->setEnabled(enabled);
  if (m_btnMeshRun) m_btnMeshRun->setEnabled(enabled);

  if (m_blendModelPath) m_blendModelPath->setEnabled(enabled);
  if (m_blendInputName) m_blendInputName->setEnabled(enabled);
  if (m_blendOutputName) m_blendOutputName->setEnabled(enabled);
  if (m_blendOutputMode) m_blendOutputMode->setEnabled(enabled);
  if (m_blendAdaptivePath) m_blendAdaptivePath->setEnabled(enabled);
  if (m_btnBlendBrowse) m_btnBlendBrowse->setEnabled(enabled);
  if (m_btnBlendRun) m_btnBlendRun->setEnabled(enabled);

  if (m_btnCancel) m_btnCancel->setEnabled(busy);
}

bool AiAssistWidget::shouldSaveProjectAfterRun(int processedChannels, bool /*cancelled*/) {
  return processedChannels > 0;
}

void AiAssistWidget::logLine(const QString& s) {
  const QString ts = QDateTime::currentDateTime().toString("hh:mm:ss");
  m_log->appendPlainText(QString("[%1] %2").arg(ts, s));
}

std::vector<int> AiAssistWidget::selectedChannelIndices() const {
  std::vector<int> out;
  if (!m_channelList || m_channelList->count() == 0) {
    out.reserve(m_project.channels.size());
    for (size_t i=0;i<m_project.channels.size();++i) out.push_back((int)i);
    return out;
  }
  for (int r=0;r<m_channelList->count();++r) {
    auto* it = m_channelList->item(r);
    if (!it) continue;
    if (it->checkState() != Qt::Checked) continue;
    bool ok=false;
    const int idx = it->data(Qt::UserRole).toInt(&ok);
    if (ok) out.push_back(idx);
  }
  if (out.empty()) {
    out.reserve(m_project.channels.size());
    for (size_t i=0;i<m_project.channels.size();++i) out.push_back((int)i);
  }
  return out;
}

void AiAssistWidget::onBrowseMeshModel() {
  const QString f = QFileDialog::getOpenFileName(this, "Select mesh refine ONNX model", QString(), "ONNX Model (*.onnx)");
  if (!f.isEmpty()) m_meshModelPath->setText(f);
}

void AiAssistWidget::onBrowseBlendModel() {
  const QString f = QFileDialog::getOpenFileName(this, "Select blend refine ONNX model", QString(), "ONNX Model (*.onnx)");
  if (!f.isEmpty()) m_blendModelPath->setText(f);
}

void AiAssistWidget::onCancel() {
  m_cancel.store(true);
}

void AiAssistWidget::onRunMeshRefine() {
  if (m_running.load()) { logLine("Busy."); return; }
  if (!m_projectDir.has_value()) { logLine("ProjectDir is not set."); return; }
  if (!cir::ai::OnnxRuntimeModel::IsAvailable()) {
    QMessageBox::warning(this, "AI Assist", "ONNX Runtime is not available. Rebuild cir_ai with ONNX Runtime.");
    return;
  }
#if !CIR_HAS_OPENCV
  QMessageBox::warning(this, "AI Assist", "OpenCV is required for this tool.");
  return;
#else
  MeshRefineRunOptions options;
  options.modelPath = m_meshModelPath ? std::filesystem::path(m_meshModelPath->text().toStdString()) : std::filesystem::path{};
  options.inputName = m_meshInputName ? m_meshInputName->text().toStdString() : "uv_map";
  options.outputName = m_meshOutputName ? m_meshOutputName->text().toStdString() : "delta_uv";
  options.edgeInputName = m_meshEdgeInputName ? m_meshEdgeInputName->text().toStdString() : "edge_map";
  options.edgePath = m_meshEdgePath ? std::filesystem::path(m_meshEdgePath->text().toStdString()) : std::filesystem::path{};
  options.concatEdge = m_meshEdgeConcat && m_meshEdgeConcat->isChecked();
  options.strength = m_meshStrength ? (float)m_meshStrength->value() : 1.0f;

  if (options.modelPath.empty()) {
    logLine("Mesh model path is empty.");
    return;
  }
  if (!std::filesystem::exists(options.modelPath)) {
    logLine(QString("Mesh model not found: %1").arg(QString::fromStdString(options.modelPath.string())));
    return;
  }

  const std::vector<int> indices = selectedChannelIndices();
  const std::filesystem::path projectDir = *m_projectDir;
  const cir::Project projectSnapshot = m_project;
  const std::vector<cir::Mesh> meshSnapshot = m_meshes;
  m_cancel.store(false);
  m_running.store(true);
  setUiBusy(true);
  m_progress->setValue(0);

  if (m_worker.joinable()) m_worker.join();
  m_worker = std::thread([this, indices, projectDir, projectSnapshot, meshSnapshot, options]() mutable {
    runMeshRefineWorker(std::move(indices),
                        projectDir,
                        projectSnapshot,
                        meshSnapshot,
                        std::move(options));
  });
#endif
}

void AiAssistWidget::onRunBlendRefine() {
  if (m_running.load()) { logLine("Busy."); return; }
  if (!m_projectDir.has_value()) { logLine("ProjectDir is not set."); return; }
  if (!cir::ai::OnnxRuntimeModel::IsAvailable()) {
    QMessageBox::warning(this, "AI Assist", "ONNX Runtime is not available. Rebuild cir_ai with ONNX Runtime.");
    return;
  }
#if !CIR_HAS_OPENCV
  QMessageBox::warning(this, "AI Assist", "OpenCV is required for this tool.");
  return;
#else
  BlendRefineRunOptions options;
  options.modelPath = m_blendModelPath ? std::filesystem::path(m_blendModelPath->text().toStdString()) : std::filesystem::path{};
  options.inputName = m_blendInputName ? m_blendInputName->text().toStdString() : "mask";
  options.outputName = m_blendOutputName ? m_blendOutputName->text().toStdString() : "mask_refined";
  options.outputMode = m_blendOutputMode ? m_blendOutputMode->currentData().toInt() : 0;
  options.adaptivePath = m_blendAdaptivePath ? std::filesystem::path(m_blendAdaptivePath->text().toStdString()) : std::filesystem::path{};

  if (options.modelPath.empty()) {
    logLine("Blend model path is empty.");
    return;
  }
  if (!std::filesystem::exists(options.modelPath)) {
    logLine(QString("Blend model not found: %1").arg(QString::fromStdString(options.modelPath.string())));
    return;
  }

  const std::vector<int> indices = selectedChannelIndices();
  const std::filesystem::path projectDir = *m_projectDir;
  const cir::Project projectSnapshot = m_project;
  const std::vector<cir::Mesh> meshSnapshot = m_meshes;
  m_cancel.store(false);
  m_running.store(true);
  setUiBusy(true);
  m_progress->setValue(0);

  if (m_worker.joinable()) m_worker.join();
  m_worker = std::thread([this, indices, projectDir, projectSnapshot, meshSnapshot, options]() mutable {
    runBlendRefineWorker(std::move(indices),
                         projectDir,
                         projectSnapshot,
                         meshSnapshot,
                         std::move(options));
  });
#endif
}

#if CIR_HAS_OPENCV
static bool tensorToDeltaUV(const cir::ai::TensorF32& t, int H, int W, cv::Mat* out_delta_uv) {
  if (!out_delta_uv) return false;
  // Accept either [1,2,H,W] or [1,H,W,2]
  if (t.shape.size() == 4 && t.data.size() == (size_t)(2*H*W)) {
    if (t.shape[1] == 2 && t.shape[2] == H && t.shape[3] == W) {
      cv::Mat duv(H, W, CV_32FC2);
      const float* p = t.data.data();
      for (int y=0;y<H;++y) {
        for (int x=0;x<W;++x) {
          const float du = p[0*H*W + y*W + x];
          const float dv = p[1*H*W + y*W + x];
          duv.at<cv::Vec2f>(y,x) = cv::Vec2f(du,dv);
        }
      }
      *out_delta_uv = duv;
      return true;
    }
    if (t.shape[3] == 2 && t.shape[1] == H && t.shape[2] == W) {
      cv::Mat duv(H, W, CV_32FC2);
      const float* p = t.data.data();
      for (int y=0;y<H;++y) {
        for (int x=0;x<W;++x) {
          const size_t idx = ((size_t)y*W + (size_t)x)*2;
          duv.at<cv::Vec2f>(y,x) = cv::Vec2f(p[idx+0], p[idx+1]);
        }
      }
      *out_delta_uv = duv;
      return true;
    }
  }
  return false;
}

static bool tensorToMaskU8(const cir::ai::TensorF32& t, int H, int W, cv::Mat* out_u8) {
  if (!out_u8) return false;
  // Accept [1,1,H,W] or [1,H,W,1]
  if (t.data.empty()) return false;
  if (t.shape.size() == 4 && (int)t.shape[2]==H && (int)t.shape[3]==W) {
    if ((int)t.shape[1]==1 && (int)t.data.size()==H*W) {
      cv::Mat m(H, W, CV_8U);
      for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
        float v = t.data[(size_t)y*W + (size_t)x];
        v = std::clamp(v, 0.0f, 1.0f);
        m.at<uint8_t>(y,x) = (uint8_t)std::round(v*255.0f);
      }
      *out_u8 = m;
      return true;
    }
  }
  if (t.shape.size() == 4 && (int)t.shape[1]==H && (int)t.shape[2]==W && (int)t.shape[3]==1 && (int)t.data.size()==H*W) {
    cv::Mat m(H, W, CV_8U);
    for (int y=0;y<H;++y) for (int x=0;x<W;++x) {
      float v = t.data[(size_t)y*W + (size_t)x];
      v = std::clamp(v, 0.0f, 1.0f);
      m.at<uint8_t>(y,x) = (uint8_t)std::round(v*255.0f);
    }
    *out_u8 = m;
    return true;
  }
  return false;
}
#endif

void AiAssistWidget::runMeshRefineWorker(std::vector<int> indices,
                                         std::filesystem::path projectDir,
                                         cir::Project project,
                                         std::vector<cir::Mesh> meshes,
                                         MeshRefineRunOptions options) {
#if !CIR_HAS_OPENCV
  m_running.store(false);
  QMetaObject::invokeMethod(this, [this]() { setUiBusy(false); }, Qt::QueuedConnection);
  return;
#else
  auto finishRun = [this]() {
    m_running.store(false);
    QMetaObject::invokeMethod(this, [this]() { setUiBusy(false); }, Qt::QueuedConnection);
  };
  auto safeLog = [this](const QString& s) {
    QMetaObject::invokeMethod(this, [this,s](){ logLine(s); }, Qt::QueuedConnection);
  };
  auto setProg = [this](int v) {
    QMetaObject::invokeMethod(this, [this,v](){ m_progress->setValue(v); }, Qt::QueuedConnection);
  };

  safeLog("AI Mesh Refine: begin");

  cir::ai::OnnxRuntimeModel model;
  std::string err;
  if (!model.Load(options.modelPath.string(), &err)) {
    safeLog(QString("Load model failed: %1").arg(QString::fromStdString(err)));
    finishRun();
    return;
  }

  const int N = (int)project.channels.size();
  std::vector<cir::Mesh> outMeshes = std::move(meshes);
  if (outMeshes.size() < (size_t)N) outMeshes.resize((size_t)N);

  int done = 0;
  for (int idx : indices) {
    if (m_cancel.load()) break;
    if (idx < 0 || idx >= N) continue;

    auto& ch = project.channels[idx];
    const std::filesystem::path chanDir = projectDir / "channels" / ch.id;
    std::filesystem::create_directories(chanDir);

    // Load UV map created by StructuredLight auto-calibration
    const std::filesystem::path uvPath = chanDir / "uv_auto.bin";
    cv::Mat uv;
    if (!cir::calib::LoadUVMapF32C2(uvPath.string(), &uv)) {
      safeLog(QString("Channel %1: uv_auto.bin missing. Run Structured Light first.").arg(QString::fromStdString(ch.id)));
      continue;
    }
    const int H = uv.rows;
    const int W = uv.cols;

    const bool wantEdge = options.concatEdge || !options.edgeInputName.empty();
    cv::Mat edgeF;
    if (wantEdge && !options.edgePath.empty()) {
      const std::filesystem::path edgeAbs = resolveChannelPath(projectDir, chanDir, options.edgePath);
      if (!loadEdgeMap01(edgeAbs, H, W, &edgeF)) {
        safeLog(QString("Channel %1: edge map not found/loaded; using zeros.").arg(QString::fromStdString(ch.id)));
      }
    }
    if (wantEdge && edgeF.empty()) {
      edgeF = cv::Mat(H, W, CV_32F, cv::Scalar(0));
    }

    // Build input tensor from uv map (optionally + edge).
    cir::ai::TensorF32 in;
    if (options.concatEdge) {
      in.shape = {1, 3, H, W};
      in.data.resize((size_t)3 * (size_t)H * (size_t)W);
    } else {
      in.shape = {1, 2, H, W};
      in.data.resize((size_t)2 * (size_t)H * (size_t)W);
    }
    for (int y=0;y<H;++y) {
      for (int x=0;x<W;++x) {
        const cv::Vec2f v = uv.at<cv::Vec2f>(y,x);
        in.data[(size_t)0*H*W + (size_t)y*W + (size_t)x] = v[0];
        in.data[(size_t)1*H*W + (size_t)y*W + (size_t)x] = v[1];
        if (options.concatEdge) {
          const float e = edgeF.empty() ? 0.0f : std::clamp(edgeF.at<float>(y,x), 0.0f, 1.0f);
          in.data[(size_t)2*H*W + (size_t)y*W + (size_t)x] = e;
        }
      }
    }

    std::vector<std::pair<std::string, cir::ai::TensorF32>> inputs;
    inputs.reserve(options.concatEdge ? 1u : 2u);
    inputs.push_back({options.inputName, in});
    if (!options.concatEdge && wantEdge && !options.edgeInputName.empty()) {
      cir::ai::TensorF32 edgeIn;
      edgeIn.shape = {1, 1, H, W};
      edgeIn.data.resize((size_t)H * (size_t)W);
      for (int y=0;y<H;++y) {
        for (int x=0;x<W;++x) {
          edgeIn.data[(size_t)y*W + (size_t)x] =
            std::clamp(edgeF.at<float>(y,x), 0.0f, 1.0f);
        }
      }
      inputs.push_back({options.edgeInputName, std::move(edgeIn)});
    }

    std::vector<cir::ai::TensorF32> outs;
    if (!model.Run(inputs, {options.outputName}, &outs, &err) || outs.empty()) {
      safeLog(QString("Channel %1: inference failed: %2").arg(QString::fromStdString(ch.id), QString::fromStdString(err)));
      continue;
    }

    cv::Mat duv;
    if (!tensorToDeltaUV(outs[0], H, W, &duv)) {
      safeLog(QString("Channel %1: unexpected output shape.").arg(QString::fromStdString(ch.id)));
      continue;
    }

    cv::Mat uvRef = uv.clone();
    for (int y=0;y<H;++y) {
      for (int x=0;x<W;++x) {
        cv::Vec2f a = uv.at<cv::Vec2f>(y,x);
        cv::Vec2f d = duv.at<cv::Vec2f>(y,x);
        cv::Vec2f r(a[0] + options.strength*d[0], a[1] + options.strength*d[1]);
        r[0] = std::clamp(r[0], 0.0f, 1.0f);
        r[1] = std::clamp(r[1], 0.0f, 1.0f);
        uvRef.at<cv::Vec2f>(y,x) = r;
      }
    }

    // Save refined UV + mesh.
    const auto uvOutPath = chanDir / "uv_ai.bin";
    cir::calib::SaveUVMapF32C2(uvOutPath.string(), uvRef);

    const int gridW = ch.mesh.grid_w > 1 ? ch.mesh.grid_w : 32;
    const int gridH = ch.mesh.grid_h > 1 ? ch.mesh.grid_h : 18;
    cir::Mesh mesh = makeMeshFromProjToCanvasUV(uvRef, gridW, gridH);

    const auto meshPath = chanDir / "warp_ai.cirmesh";
    cir::MeshIO::Save(meshPath, mesh);
    ch.mesh.path = (std::filesystem::path("channels") / ch.id / "warp_ai.cirmesh").string();
    outMeshes[(size_t)idx] = mesh;

    safeLog(QString("Channel %1: mesh refined -> warp_ai.cirmesh").arg(QString::fromStdString(ch.id)));
    done++;
    setProg((int)((float)done / (float)std::max(1,(int)indices.size()) * 100.0f));
  }

  if (shouldSaveProjectAfterRun(done, m_cancel.load())) {
    safeLog("Saving project JSON ...");
    cir::ProjectIO::SaveToDir(projectDir, project);
  } else if (m_cancel.load()) {
    safeLog("AI Mesh Refine: cancelled.");
  } else {
    safeLog("AI Mesh Refine: nothing was updated.");
  }

  if (!m_cancel.load()) {
    setProg(100);
    safeLog("AI Mesh Refine: done");
  }

  if (done > 0) {
    QMetaObject::invokeMethod(this, [this, project = std::move(project), meshes = std::move(outMeshes)]() mutable {
      m_project = project;
      m_meshes = meshes;
      emit projectUpdated(m_project, m_meshes);
    }, Qt::BlockingQueuedConnection);
  }

  finishRun();
#endif
}

void AiAssistWidget::runBlendRefineWorker(std::vector<int> indices,
                                          std::filesystem::path projectDir,
                                          cir::Project project,
                                          std::vector<cir::Mesh> meshes,
                                          BlendRefineRunOptions options) {
#if !CIR_HAS_OPENCV
  m_running.store(false);
  QMetaObject::invokeMethod(this, [this]() { setUiBusy(false); }, Qt::QueuedConnection);
  return;
#else
  auto finishRun = [this]() {
    m_running.store(false);
    QMetaObject::invokeMethod(this, [this]() { setUiBusy(false); }, Qt::QueuedConnection);
  };
  auto safeLog = [this](const QString& s) {
    QMetaObject::invokeMethod(this, [this,s](){ logLine(s); }, Qt::QueuedConnection);
  };
  auto setProg = [this](int v) {
    QMetaObject::invokeMethod(this, [this,v](){ m_progress->setValue(v); }, Qt::QueuedConnection);
  };

  safeLog("AI Blend Refine: begin");

  cir::ai::OnnxRuntimeModel model;
  std::string err;
  if (!model.Load(options.modelPath.string(), &err)) {
    safeLog(QString("Load model failed: %1").arg(QString::fromStdString(err)));
    finishRun();
    return;
  }

  const int N = (int)project.channels.size();
  std::vector<cir::Mesh> outMeshes = std::move(meshes);
  if (outMeshes.size() < (size_t)N) outMeshes.resize((size_t)N);

  int done = 0;
  for (int idx : indices) {
    if (m_cancel.load()) break;
    if (idx < 0 || idx >= N) continue;

    auto& ch = project.channels[idx];
    const std::filesystem::path chanDir = projectDir / "channels" / ch.id;
    std::filesystem::create_directories(chanDir);

    // Load existing mask (if any). Fallback to blend_auto.png.
    std::filesystem::path maskAbs = chanDir / "blend_auto.png";
    if (!ch.blend.path.empty()) {
      maskAbs = resolveChannelPath(projectDir, chanDir, ch.blend.path);
    }

    cv::Mat maskU8 = cv::imread(maskAbs.string(), cv::IMREAD_GRAYSCALE);
    if (maskU8.empty()) {
      safeLog(QString("Channel %1: mask not found: %2").arg(QString::fromStdString(ch.id), QString::fromStdString(maskAbs.string())));
      continue;
    }

    const int H = maskU8.rows;
    const int W = maskU8.cols;

    // Input tensor [1,1,H,W] normalized
    cir::ai::TensorF32 in;
    in.shape = {1,1,H,W};
    in.data.resize((size_t)H*(size_t)W);
    for (int y=0;y<H;++y) {
      for (int x=0;x<W;++x) {
        in.data[(size_t)y*W + (size_t)x] = (float)maskU8.at<uint8_t>(y,x) / 255.0f;
      }
    }

    std::vector<cir::ai::TensorF32> outs;
    if (!model.Run({{options.inputName, in}}, {options.outputName}, &outs, &err) || outs.empty()) {
      safeLog(QString("Channel %1: inference failed: %2").arg(QString::fromStdString(ch.id), QString::fromStdString(err)));
      continue;
    }

    cv::Mat refinedU8;
    if (!tensorToMaskU8(outs[0], H, W, &refinedU8)) {
      safeLog(QString("Channel %1: unexpected output shape.").arg(QString::fromStdString(ch.id)));
      continue;
    }

    if (options.outputMode == 1) {
      std::filesystem::path rel = options.adaptivePath;
      if (rel.empty()) rel = "blend_confidence_ai.png";
      const auto outPath = resolveChannelPath(projectDir, chanDir, rel);
      std::filesystem::create_directories(outPath.parent_path());
      cv::imwrite(outPath.string(), refinedU8);

      const auto fallbackRel = std::filesystem::path("channels") / ch.id / outPath.filename();
      ch.blend.adaptive.map_path = relPathForProject(projectDir, outPath, fallbackRel).string();
      ch.blend.adaptive.enabled = true;
      ch.blend.adaptive.mode = "confidence";
      if (ch.blend.adaptive.strength <= 0.0f) ch.blend.adaptive.strength = 1.0f;

      safeLog(QString("Channel %1: confidence map -> %2")
                .arg(QString::fromStdString(ch.id), QString::fromStdString(ch.blend.adaptive.map_path)));
    } else {
      const auto outPath = chanDir / "blend_ai.png";
      cv::imwrite(outPath.string(), refinedU8);
      ch.blend.path = (std::filesystem::path("channels") / ch.id / "blend_ai.png").string();

      safeLog(QString("Channel %1: blend refined -> blend_ai.png").arg(QString::fromStdString(ch.id)));
    }
    done++;
    setProg((int)((float)done / (float)std::max(1,(int)indices.size()) * 100.0f));
  }

  if (shouldSaveProjectAfterRun(done, m_cancel.load())) {
    safeLog("Saving project JSON ...");
    cir::ProjectIO::SaveToDir(projectDir, project);
  } else if (m_cancel.load()) {
    safeLog("AI Blend Refine: cancelled.");
  } else {
    safeLog("AI Blend Refine: nothing was updated.");
  }

  if (!m_cancel.load()) {
    setProg(100);
    safeLog("AI Blend Refine: done");
  }

  if (done > 0) {
    QMetaObject::invokeMethod(this, [this, project = std::move(project), meshes = std::move(outMeshes)]() mutable {
      m_project = project;
      m_meshes = meshes;
      emit projectUpdated(m_project, m_meshes);
    }, Qt::BlockingQueuedConnection);
  }

  finishRun();
#endif
}

} // namespace calib_ui
