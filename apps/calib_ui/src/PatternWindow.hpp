#pragma once
#include <QMainWindow>
#include <QImage>
#include <optional>

namespace calib_ui {

// Fullscreen window used by Phase 7 Structured Light to show patterns on a specific projector/screen.
class PatternWindow : public QMainWindow {
  Q_OBJECT
public:
  explicit PatternWindow(QWidget* parent=nullptr);
  ~PatternWindow() override = default;

  void bindToScreenIndex(int screenIndex);
  int screenIndex() const { return m_screenIndex; }

  void setPatternImage(const QImage& img);

protected:
  void showEvent(QShowEvent* e) override;

private:
  void applyScreenPlacement(bool forceFullscreen);

  class PatternCanvas;
  PatternCanvas* m_canvas = nullptr;
  int m_screenIndex = -1;
  bool m_needsReposition = true;
};

} // namespace calib_ui
