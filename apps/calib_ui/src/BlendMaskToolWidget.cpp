#include "BlendMaskToolWidget.hpp"

#include <QVBoxLayout>
#include <QHBoxLayout>
#include <QGridLayout>
#include <QComboBox>
#include <QDoubleSpinBox>
#include <QCheckBox>
#include <QLabel>
#include <QPushButton>
#include <QPixmap>
#include <QImage>
#include <algorithm>
#include <cmath>

namespace calib_ui {

static QDoubleSpinBox* makeDouble(double min, double max, double step, int decimals) {
  auto* s = new QDoubleSpinBox();
  s->setRange(min, max);
  s->setSingleStep(step);
  s->setDecimals(decimals);
  return s;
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

BlendMaskToolWidget::BlendMaskToolWidget(QWidget* parent) : QWidget(parent) {
  auto* root = new QVBoxLayout(this);

  auto* grid = new QGridLayout();
  configureGrid(grid);
  int row = 0;
  m_mode = new QComboBox(this);
  m_mode->addItem("All Ones (no blend)");
  m_mode->addItem("Fade Right");
  m_mode->addItem("Fade Left");
  m_mode->addItem("Fade Both (Horizontal)");
  m_mode->addItem("Fade Top");
  m_mode->addItem("Fade Bottom");
  m_mode->addItem("Fade Both (Vertical)");

  m_rampPercent = makeDouble(0.0, 80.0, 1.0, 1);
  m_rampPercent->setValue(20.0);

  m_invert = new QCheckBox("Invert mask", this);
  m_invert->setChecked(false);

  m_gamma = makeDouble(0.1, 5.0, 0.1, 2);
  m_gamma->setValue(1.0);

  grid->addWidget(makeFormLabel("Mode", this), row, 0);
  grid->addWidget(m_mode, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("Ramp width (%)", this), row, 0);
  grid->addWidget(m_rampPercent, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("", this), row, 0);
  grid->addWidget(m_invert, row, 1);
  ++row;
  grid->addWidget(makeFormLabel("Blend Gamma (stored in project)", this), row, 0);
  grid->addWidget(m_gamma, row, 1);
  ++row;
  root->addLayout(grid);

  auto* buttons = new QHBoxLayout();
  m_btnGenerate = new QPushButton("Generate", this);
  m_btnClear = new QPushButton("Clear", this);
  buttons->addWidget(m_btnGenerate);
  buttons->addWidget(m_btnClear);
  buttons->addStretch(1);
  root->addLayout(buttons);

  m_preview = new QLabel(this);
  m_preview->setMinimumHeight(320);
  m_preview->setAlignment(Qt::AlignCenter);
  m_preview->setText("No mask yet. Click Generate.");
  root->addWidget(m_preview);

  connect(m_btnGenerate, &QPushButton::clicked, this, &BlendMaskToolWidget::onGenerateClicked);
  connect(m_btnClear, &QPushButton::clicked, this, &BlendMaskToolWidget::onClearClicked);

  connect(m_mode, qOverload<int>(&QComboBox::currentIndexChanged), this, &BlendMaskToolWidget::onAnyChanged);
  connect(m_rampPercent, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &BlendMaskToolWidget::onAnyChanged);
  connect(m_invert, &QCheckBox::stateChanged, this, &BlendMaskToolWidget::onAnyChanged);
  connect(m_gamma, qOverload<double>(&QDoubleSpinBox::valueChanged), this, &BlendMaskToolWidget::onAnyChanged);
}

void BlendMaskToolWidget::setSuggestedOutputSize(int w, int h) {
  m_outW = std::max(16, w);
  m_outH = std::max(16, h);
}

void BlendMaskToolWidget::setBlendGamma(float g) {
  m_gamma->setValue(g);
}

float BlendMaskToolWidget::blendGamma() const {
  return (float)m_gamma->value();
}

void BlendMaskToolWidget::setCurrentMask(const QImage& img) {
  m_mask = img;
  updatePreview(m_mask);
}

QImage BlendMaskToolWidget::generateMask() const {
  const int w = m_outW;
  const int h = m_outH;
  QImage img(w, h, QImage::Format_Grayscale8);

  const int mode = m_mode->currentIndex();
  const double rampPct = m_rampPercent->value() / 100.0;
  const int rampW = std::max(1, (int)std::round(w * rampPct));
  const int rampH = std::max(1, (int)std::round(h * rampPct));

  auto clamp01 = [](double x){ return std::max(0.0, std::min(1.0, x)); };

  for (int y=0; y<h; ++y) {
    uchar* row = img.scanLine(y);
    for (int x=0; x<w; ++x) {
      double v = 1.0;

      if (mode == 0) {
        v = 1.0;
      } else if (mode == 1) { // fade right
        int start = w - rampW;
        if (x >= start) v = 1.0 - (double)(x - start) / (double)std::max(1, rampW-1);
      } else if (mode == 2) { // fade left
        int end = rampW;
        if (x < end) v = (double)x / (double)std::max(1, end-1);
      } else if (mode == 3) { // both horiz
        int endL = rampW;
        int startR = w - rampW;
        if (x < endL) v = (double)x / (double)std::max(1, endL-1);
        else if (x >= startR) v = 1.0 - (double)(x - startR) / (double)std::max(1, rampW-1);
      } else if (mode == 4) { // fade top
        int end = rampH;
        if (y < end) v = (double)y / (double)std::max(1, end-1);
      } else if (mode == 5) { // fade bottom
        int start = h - rampH;
        if (y >= start) v = 1.0 - (double)(y - start) / (double)std::max(1, rampH-1);
      } else if (mode == 6) { // both vert
        int endT = rampH;
        int startB = h - rampH;
        if (y < endT) v = (double)y / (double)std::max(1, endT-1);
        else if (y >= startB) v = 1.0 - (double)(y - startB) / (double)std::max(1, rampH-1);
      }

      v = clamp01(v);
      if (m_invert->isChecked()) v = 1.0 - v;

      row[x] = (uchar)std::round(v * 255.0);
    }
  }

  return img;
}

void BlendMaskToolWidget::updatePreview(const QImage& img) {
  if (img.isNull()) {
    m_preview->setText("No mask.");
    return;
  }
  // Scale for preview
  QImage scaled = img.scaled(m_preview->width(), m_preview->height(), Qt::KeepAspectRatio);
  m_preview->setPixmap(QPixmap::fromImage(scaled));
}

void BlendMaskToolWidget::onGenerateClicked() {
  m_mask = generateMask();
  updatePreview(m_mask);
  emit blendMaskChanged();
}

void BlendMaskToolWidget::onClearClicked() {
  m_mask = QImage();
  m_preview->setText("No mask.");
  emit blendMaskChanged();
}

void BlendMaskToolWidget::onAnyChanged() {
  // Update project gamma externally via MainWindow sync; also allow user to generate again
  emit blendMaskChanged();
}

} // namespace calib_ui
