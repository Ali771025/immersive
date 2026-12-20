#pragma once
#include <QWidget>
#include <QImage>

class QComboBox;
class QDoubleSpinBox;
class QSpinBox;
class QCheckBox;
class QLabel;
class QPushButton;

namespace calib_ui {

// Phase 5: simple blend-mask generator tool.
// Generates a grayscale mask in OUTPUT space (top-left origin).
// User chooses ramp style and width, and can preview + save via project save.
class BlendMaskToolWidget : public QWidget {
  Q_OBJECT
public:
  explicit BlendMaskToolWidget(QWidget* parent = nullptr);

  void setSuggestedOutputSize(int w, int h);
  void setBlendGamma(float g);

  // Current generated/loaded mask (may be null if none yet)
  void setCurrentMask(const QImage& img);
  const QImage& currentMask() const { return m_mask; }

  float blendGamma() const;

  // Generate a new mask from current settings (does not auto-save)
  QImage generateMask() const;

signals:
  void blendMaskChanged();

private slots:
  void onGenerateClicked();
  void onClearClicked();
  void onAnyChanged();

private:
  void updatePreview(const QImage& img);

  int m_outW = 1920;
  int m_outH = 1080;
  QImage m_mask;

  // UI
  QComboBox* m_mode = nullptr;
  QDoubleSpinBox* m_rampPercent = nullptr;
  QCheckBox* m_invert = nullptr;
  QLabel* m_preview = nullptr;
  QPushButton* m_btnGenerate = nullptr;
  QPushButton* m_btnClear = nullptr;
  QDoubleSpinBox* m_gamma = nullptr;
};

} // namespace calib_ui
