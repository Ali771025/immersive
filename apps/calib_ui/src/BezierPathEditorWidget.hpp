#pragma once
#include <QWidget>
#include <cir/Types.hpp>

// Phase 5.2+: Bezier spline editor for coverage polygons.
// - Closed cubic Bezier path in normalized output coordinates [0..1] with top-left origin.
// - Edit anchors and handles
// - Insert anchor (double-click on curve)
// - Delete anchor (select + Delete key)
namespace calib_ui {

class BezierPathEditorWidget : public QWidget {
  Q_OBJECT
public:
  explicit BezierPathEditorWidget(QWidget* parent = nullptr);

  void setActivePath(const cir::BezierPath& path);
  cir::BezierPath activePath() const { return m_active; }

  void setBackgroundPaths(const std::vector<cir::BezierPath>& paths);

  void initRectangle();
  void clear();

signals:
  void pathChanged();

protected:
  void paintEvent(QPaintEvent*) override;
  void mousePressEvent(QMouseEvent*) override;
  void mouseMoveEvent(QMouseEvent*) override;
  void mouseReleaseEvent(QMouseEvent*) override;
  void mouseDoubleClickEvent(QMouseEvent*) override;
  void keyPressEvent(QKeyEvent*) override;

private:
  enum class HitType { None, Anchor, HandleIn, HandleOut };

  struct Hit {
    HitType type = HitType::None;
    int anchorIndex = -1;
  };

  QRectF canvasRect() const;
  QPointF normToPx(const cir::Vec2f& p) const;
  cir::Vec2f pxToNorm(const QPointF& p) const;

  Hit hitTest(const QPointF& mousePx) const;
  int findNearestSegment(const QPointF& mousePx, float* outT) const;

  static QPointF evalCubic(const QPointF& p0, const QPointF& p1,
                           const QPointF& p2, const QPointF& p3, float t);
  static QPointF evalCubicDeriv(const QPointF& p0, const QPointF& p1,
                                const QPointF& p2, const QPointF& p3, float t);

  void clampAnchor(int i);

  cir::BezierPath m_active;
  std::vector<cir::BezierPath> m_bg;

  Hit m_selected{};
  bool m_dragging = false;

  // Drag offset in normalized coords (for smooth dragging)
  cir::Vec2f m_dragOffset{};
};

} // namespace calib_ui
