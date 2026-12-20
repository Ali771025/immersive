#include "PatternWindow.hpp"

#include <QPainter>
#include <QScreen>
#include <QGuiApplication>
#include <QWindow>
#include <QShowEvent>

namespace calib_ui {

class PatternWindow::PatternCanvas : public QWidget {
public:
  explicit PatternCanvas(QWidget* parent=nullptr) : QWidget(parent) {
    setAutoFillBackground(true);
  }

  void setImage(const QImage& img) {
    m_img = img;
    update();
  }

protected:
  void paintEvent(QPaintEvent*) override {
    QPainter p(this);
    p.setRenderHint(QPainter::Antialiasing, false);
    p.setRenderHint(QPainter::SmoothPixmapTransform, false);
    p.fillRect(rect(), Qt::black);
    if (m_img.isNull()) return;

    // Draw scaled to fill (keep aspect? For structured light we want exact pixel mapping,
    // so we stretch to the full window).
    p.drawImage(rect(), m_img);
  }

private:
  QImage m_img;
};

PatternWindow::PatternWindow(QWidget* parent) : QMainWindow(parent) {
  setWindowTitle("PatternWindow");
  setWindowFlags(Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
  m_canvas = new PatternCanvas(this);
  setCentralWidget(m_canvas);
}

void PatternWindow::applyScreenPlacement(bool forceFullscreen) {
  const auto screens = QGuiApplication::screens();
  if (m_screenIndex >= 0 && m_screenIndex < screens.size()) {
    QScreen* target = screens[m_screenIndex];
    if (windowHandle()) {
      windowHandle()->setScreen(target);
    }
    setGeometry(target->geometry());
  }
  if (forceFullscreen || !isFullScreen()) {
    showFullScreen();
  }
}

void PatternWindow::bindToScreenIndex(int screenIndex) {
  m_screenIndex = screenIndex;
  m_needsReposition = true;
  if (isVisible()) {
    applyScreenPlacement(true);
    m_needsReposition = false;
  }
}

void PatternWindow::setPatternImage(const QImage& img) {
  if (m_canvas) m_canvas->setImage(img);
}

void PatternWindow::showEvent(QShowEvent* e) {
  QMainWindow::showEvent(e);

  if (!m_needsReposition) return;
  m_needsReposition = false;
  applyScreenPlacement(true);
}

} // namespace calib_ui
