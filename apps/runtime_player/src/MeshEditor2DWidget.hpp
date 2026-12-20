#pragma once

#include <QWidget>
#include <QPointF>
#include <cir/Mesh.hpp>

namespace runtime_player {

class MeshEditor2DWidget : public QWidget {
  Q_OBJECT
public:
  explicit MeshEditor2DWidget(QWidget* parent = nullptr);

  void setMesh(const cir::Mesh& mesh);
  const cir::Mesh& mesh() const { return m_mesh; }

signals:
  void meshEdited(const cir::Mesh& mesh);
  void vertexHovered(int index);  // سیگنال جدید برای hover

protected:
  void paintEvent(QPaintEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void leaveEvent(QEvent* e) override;  // برای reset hover

private:
  QPointF posToPixel(float ndcX, float ndcY) const;
  void pixelToPos(const QPointF& px, float& outX, float& outY) const;
  int findNearestVertex(const QPointF& mousePx, float radiusPx) const;
  
  void updateHoverState(const QPoint& mousePos);  // تابع کمکی جدید

  cir::Mesh m_mesh;
  int m_activeIndex = -1;
  int m_hoverIndex = -1;   // فیلد جدید
  bool m_dragging = false;
  
  // تنظیمات hover
  float m_hoverRadius = 12.0f;  // شعاع تشخیص hover (پیکسل)
};

} // namespace runtime_player
