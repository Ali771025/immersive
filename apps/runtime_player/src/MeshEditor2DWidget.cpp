#include "MeshEditor2DWidget.hpp"

#include <QPainter>
#include <QMouseEvent>
#include <QPainterPath>
#include <algorithm>

namespace runtime_player {

MeshEditor2DWidget::MeshEditor2DWidget(QWidget* parent)
  : QWidget(parent)
  , m_activeIndex(-1)
  , m_hoverIndex(-1)
  , m_dragging(false)
  , m_hoverRadius(12.0f)
{
  setMouseTracking(true);  // این قبلاً هست
  setAttribute(Qt::WA_Hover, true);  // فعال‌سازی hover events
}
void MeshEditor2DWidget::setMesh(const cir::Mesh& mesh) {
  m_mesh = mesh;
  m_activeIndex = -1;
  m_dragging = false;
  update();
}
void MeshEditor2DWidget::updateHoverState(const QPoint& mousePos) {
  if (!m_mesh.Valid()) {
    if (m_hoverIndex >= 0) {
      m_hoverIndex = -1;
      unsetCursor();
      emit vertexHovered(-1);
      update();
    }
    return;
  }
  
  int newHover = findNearestVertex(mousePos, m_hoverRadius);
  if (newHover != m_hoverIndex) {
    m_hoverIndex = newHover;
    
    // تغییر کرسر
    if (m_hoverIndex >= 0) {
      setCursor(Qt::PointingHandCursor);
    } else {
      unsetCursor();
    }
    
    // ارسال سیگنال برای سینک با preview
    emit vertexHovered(m_hoverIndex);
    
    // به‌روزرسانی بصری
    update();
  }
}
QPointF MeshEditor2DWidget::posToPixel(float ndcX, float ndcY) const {
  double w = width();
  double h = height();
  double x = (ndcX * 0.5 + 0.5) * w;
  double y = (1.0 - (ndcY * 0.5 + 0.5)) * h;
  return QPointF(x, y);
}

void MeshEditor2DWidget::pixelToPos(const QPointF& px, float& outX, float& outY) const {
  double w = width();
  double h = height();
  if (w <= 1.0 || h <= 1.0) {
    outX = 0.0f;
    outY = 0.0f;
    return;
  }
  double x = std::clamp(px.x() / w, 0.0, 1.0);
  double y = std::clamp(px.y() / h, 0.0, 1.0);
  outX = (float)(x * 2.0 - 1.0);
  outY = (float)((1.0 - y) * 2.0 - 1.0);
}

int MeshEditor2DWidget::findNearestVertex(const QPointF& mousePx, float radiusPx) const {
  if (!m_mesh.Valid()) return -1;
  int best = -1;
  double bestD2 = radiusPx * radiusPx;
  for (int y = 0; y < m_mesh.grid_h; ++y) {
    for (int x = 0; x < m_mesh.grid_w; ++x) {
      const auto& v = m_mesh.vertices[(size_t)y * m_mesh.grid_w + x];
      QPointF p = posToPixel(v.pos_x, v.pos_y);
      double dx = p.x() - mousePx.x();
      double dy = p.y() - mousePx.y();
      double d2 = dx * dx + dy * dy;
      if (d2 < bestD2) {
        bestD2 = d2;
        best = y * m_mesh.grid_w + x;
      }
    }
  }
  return best;
}

void MeshEditor2DWidget::paintEvent(QPaintEvent* event) {
  Q_UNUSED(event);
  QPainter p(this);
  p.setRenderHint(QPainter::Antialiasing);
  
  // پس‌زمینه
  p.fillRect(rect(), QColor(18, 20, 24));
  
  if (!m_mesh.Valid()) {
    p.setPen(Qt::white);
    p.drawText(rect(), Qt::AlignCenter, "No mesh loaded");
    return;
  }
  
  const int rows = m_mesh.grid_w;
  const int cols = m_mesh.grid_h;
  
  // رسم خطوط مش
  p.setPen(QPen(QColor(0, 180, 190, 150), 1.0));
  
  // خطوط افقی
  for (int r = 0; r < rows; ++r) {
    for (int c = 0; c < cols - 1; ++c) {
      int idx1 = r * cols + c;
      int idx2 = r * cols + (c + 1);
      auto& v1 = m_mesh.vertices[(size_t)idx1];
      auto& v2 = m_mesh.vertices[(size_t)idx2];
      QPointF p1 = posToPixel(v1.pos_x, v1.pos_y);
      QPointF p2 = posToPixel(v2.pos_x, v2.pos_y);
      p.drawLine(p1, p2);
    }
  }
  
  // خطوط عمودی
  for (int c = 0; c < cols; ++c) {
    for (int r = 0; r < rows - 1; ++r) {
      int idx1 = r * cols + c;
      int idx2 = (r + 1) * cols + c;
      auto& v1 = m_mesh.vertices[(size_t)idx1];
      auto& v2 = m_mesh.vertices[(size_t)idx2];
      QPointF p1 = posToPixel(v1.pos_x, v1.pos_y);
      QPointF p2 = posToPixel(v2.pos_x, v2.pos_y);
      p.drawLine(p1, p2);
    }
  }
  
  // رسم ورتکس‌ها با سه حالت متمایز
  for (size_t i = 0; i < m_mesh.vertices.size(); ++i) {
    int idx = (int)i;
    auto& v = m_mesh.vertices[i];
    QPointF pt = posToPixel(v.pos_x, v.pos_y);
    
    QColor vertexColor;
    qreal vertexRadius;
    
    // اولویت: Active > Hover > Normal
    if (idx == m_activeIndex) {
      // ورتکس فعال (در حال درگ)
      vertexColor = QColor(255, 100, 80);  // قرمز پررنگ
      vertexRadius = 5.5;
      p.setPen(QPen(QColor(255, 200, 150), 2.0));  // حاشیه روشن
    } 
    else if (idx == m_hoverIndex) {
      // ورتکس hover
      vertexColor = QColor(100, 200, 255);  // آبی روشن
      vertexRadius = 5.0;
      p.setPen(QPen(QColor(150, 220, 255), 1.5));  // حاشیه آبی
    } 
    else {
      // ورتکس معمولی
      vertexColor = QColor(255, 230, 120);  // زرد
      vertexRadius = 4.5;
      p.setPen(QPen(QColor(200, 180, 80), 1.0));
    }
    
    p.setBrush(QBrush(vertexColor));
    p.drawEllipse(pt, vertexRadius, vertexRadius);
  }
}

void MeshEditor2DWidget::mousePressEvent(QMouseEvent* e) {
  if (!m_mesh.Valid()) return;
  if (e->button() != Qt::LeftButton) return;
  
  m_activeIndex = findNearestVertex(e->pos(), 10.0f);
  m_dragging = (m_activeIndex >= 0);
  
  if (m_dragging) {
    grabMouse();
    setCursor(Qt::ClosedHandCursor);  // کرسر درگ
    update();
  }
}

void MeshEditor2DWidget::mouseMoveEvent(QMouseEvent* e) {
  if (!m_mesh.Valid()) return;
  if (!m_dragging || m_activeIndex < 0) return;

  float nx = 0.0f;
  float ny = 0.0f;
  pixelToPos(e->pos(), nx, ny);
  nx = std::clamp(nx, -1.0f, 1.0f);
  ny = std::clamp(ny, -1.0f, 1.0f);

  m_mesh.vertices[(size_t)m_activeIndex].pos_x = nx;
  m_mesh.vertices[(size_t)m_activeIndex].pos_y = ny;

  emit meshEdited(m_mesh);
  update();
  updateHoverState(e->pos());
}

void MeshEditor2DWidget::mouseReleaseEvent(QMouseEvent* e) {
  if (m_dragging && e->button() == Qt::LeftButton) {
    m_dragging = false;
    releaseMouse();
    
    // بازگشت به حالت hover
    updateHoverState(e->pos());
  }
}
void MeshEditor2DWidget::leaveEvent(QEvent* e) {
  Q_UNUSED(e);
  if (m_hoverIndex >= 0) {
    m_hoverIndex = -1;
    unsetCursor();
    emit vertexHovered(-1);
    update();
  }
}
} // namespace runtime_player
