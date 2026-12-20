#include "BezierPathEditorWidget.hpp"

#include <QPainter>
#include <QMouseEvent>
#include <QKeyEvent>
#include <QPainterPath>
#include <algorithm>
#include <cmath>

namespace calib_ui {

static float clamp01(float v) { return std::max(0.0f, std::min(1.0f, v)); }

BezierPathEditorWidget::BezierPathEditorWidget(QWidget* parent)
  : QWidget(parent) {
  setFocusPolicy(Qt::StrongFocus);
  setMouseTracking(true);
  m_active.closed = true;
}

void BezierPathEditorWidget::setActivePath(const cir::BezierPath& path) {
  m_active = path;
  m_selected = {};
  update();
}

void BezierPathEditorWidget::setBackgroundPaths(const std::vector<cir::BezierPath>& paths) {
  m_bg = paths;
  update();
}

void BezierPathEditorWidget::initRectangle() {
  m_active.closed = true;
  m_active.anchors.clear();

  cir::BezierAnchor a0; a0.p = {0.05f, 0.05f}; a0.handle_in = a0.p; a0.handle_out = a0.p;
  cir::BezierAnchor a1; a1.p = {0.95f, 0.05f}; a1.handle_in = a1.p; a1.handle_out = a1.p;
  cir::BezierAnchor a2; a2.p = {0.95f, 0.95f}; a2.handle_in = a2.p; a2.handle_out = a2.p;
  cir::BezierAnchor a3; a3.p = {0.05f, 0.95f}; a3.handle_in = a3.p; a3.handle_out = a3.p;

  m_active.anchors = {a0, a1, a2, a3};
  emit pathChanged();
  update();
}

void BezierPathEditorWidget::clear() {
  m_active.anchors.clear();
  m_selected = {};
  emit pathChanged();
  update();
}

QRectF BezierPathEditorWidget::canvasRect() const {
  const int m = 18;
  return QRectF(m, m, width() - 2*m, height() - 2*m);
}

QPointF BezierPathEditorWidget::normToPx(const cir::Vec2f& p) const {
  QRectF r = canvasRect();
  return QPointF(r.left() + p.x * r.width(),
                 r.top() + p.y * r.height());
}

cir::Vec2f BezierPathEditorWidget::pxToNorm(const QPointF& p) const {
  QRectF r = canvasRect();
  const float x = (float)((p.x() - r.left()) / std::max(1.0, r.width()));
  const float y = (float)((p.y() - r.top()) / std::max(1.0, r.height()));
  return { clamp01(x), clamp01(y) };
}

static QPainterPath buildPathNorm(const cir::BezierPath& bp) {
  QPainterPath path;
  if (bp.anchors.empty()) return path;
  auto toPt = [&](const cir::Vec2f& v) { return QPointF(v.x, v.y); };

  path.moveTo(toPt(bp.anchors[0].p));
  const int n = (int)bp.anchors.size();
  for (int i = 0; i < n - 1; ++i) {
    const auto& a = bp.anchors[i];
    const auto& b = bp.anchors[i+1];
    path.cubicTo(toPt(a.handle_out), toPt(b.handle_in), toPt(b.p));
  }
  if (bp.closed && n >= 2) {
    const auto& a = bp.anchors[n-1];
    const auto& b = bp.anchors[0];
    path.cubicTo(toPt(a.handle_out), toPt(b.handle_in), toPt(b.p));
    path.closeSubpath();
  }
  return path;
}

void BezierPathEditorWidget::paintEvent(QPaintEvent*) {
  QPainter p(this);
  p.fillRect(rect(), QColor(18,18,18));

  QRectF c = canvasRect();
  p.fillRect(c, QColor(10,10,10));

  p.setRenderHint(QPainter::Antialiasing, true);

  // background paths
  p.setPen(QPen(QColor(150,150,150,70), 1));
  for (const auto& bp : m_bg) {
    if (bp.anchors.size() < 3) continue;
    QPainterPath np = buildPathNorm(bp);
    QTransform tr;
    tr.translate(c.left(), c.top());
    tr.scale(c.width(), c.height());
    p.drawPath(tr.map(np));
  }

  // active path
  if (m_active.anchors.size() >= 3) {
    QPainterPath np = buildPathNorm(m_active);
    QTransform tr;
    tr.translate(c.left(), c.top());
    tr.scale(c.width(), c.height());

    p.setPen(QPen(QColor(0, 220, 220, 190), 2));
    p.setBrush(Qt::NoBrush);
    p.drawPath(tr.map(np));
  } else {
    p.setPen(QPen(QColor(220,220,220,130), 1));
    p.drawText(c, Qt::AlignCenter, "No path.\nUse 'Init Rect' or double-click on curve to insert.");
  }

  const float rA = 6.0f;
  const float rH = 4.0f;

  for (int i=0; i<(int)m_active.anchors.size(); ++i) {
    const auto& a = m_active.anchors[i];
    QPointF pa = normToPx(a.p);
    QPointF pin = normToPx(a.handle_in);
    QPointF pout = normToPx(a.handle_out);

    p.setPen(QPen(QColor(255,255,255,70), 1));
    p.drawLine(pa, pin);
    p.drawLine(pa, pout);

    p.setBrush(QColor(255,160,0,200));
    p.setPen(Qt::NoPen);
    p.drawEllipse(pin, rH, rH);
    p.drawEllipse(pout, rH, rH);

    bool sel = (m_selected.anchorIndex == i && m_selected.type == HitType::Anchor);
    p.setBrush(sel ? QColor(255,80,80,240) : QColor(255,255,0,230));
    p.drawEllipse(pa, rA, rA);
  }

  p.setPen(QPen(QColor(255,255,255,90), 1));
  p.setBrush(Qt::NoBrush);
  p.drawRect(c.adjusted(0.5,0.5,-0.5,-0.5));
}

BezierPathEditorWidget::Hit BezierPathEditorWidget::hitTest(const QPointF& mousePx) const {
  const float radAnchor = 9.0f;
  const float radHandle = 7.0f;

  Hit best{};
  double bestD2 = 1e9;

  for (int i=0; i<(int)m_active.anchors.size(); ++i) {
    const auto& a = m_active.anchors[i];
    QPointF pa = normToPx(a.p);
    QPointF pin = normToPx(a.handle_in);
    QPointF pout = normToPx(a.handle_out);

    auto test = [&](const QPointF& q, HitType t, float rad) {
      const double dx = q.x() - mousePx.x();
      const double dy = q.y() - mousePx.y();
      const double d2 = dx*dx + dy*dy;
      if (d2 < rad*rad && d2 < bestD2) {
        bestD2 = d2;
        best.type = t;
        best.anchorIndex = i;
      }
    };

    test(pa, HitType::Anchor, radAnchor);
    test(pin, HitType::HandleIn, radHandle);
    test(pout, HitType::HandleOut, radHandle);
  }
  return best;
}

QPointF BezierPathEditorWidget::evalCubic(const QPointF& p0, const QPointF& p1,
                                         const QPointF& p2, const QPointF& p3, float t) {
  const float u = 1.0f - t;
  const float b0 = u*u*u;
  const float b1 = 3*u*u*t;
  const float b2 = 3*u*t*t;
  const float b3 = t*t*t;
  return p0*b0 + p1*b1 + p2*b2 + p3*b3;
}

QPointF BezierPathEditorWidget::evalCubicDeriv(const QPointF& p0, const QPointF& p1,
                                              const QPointF& p2, const QPointF& p3, float t) {
  const float u = 1.0f - t;
  return (p1 - p0) * (3*u*u) + (p2 - p1) * (6*u*t) + (p3 - p2) * (3*t*t);
}

int BezierPathEditorWidget::findNearestSegment(const QPointF& mousePx, float* outT) const {
  if (m_active.anchors.size() < 2) return -1;
  const int n = (int)m_active.anchors.size();
  int bestSeg = -1;
  double bestD2 = 1e18;
  float bestT = 0.0f;

  auto evalSegPx = [&](int i, float t) {
    const auto& a = m_active.anchors[i];
    const auto& b = m_active.anchors[(i+1) % n];
    QPointF p0 = normToPx(a.p);
    QPointF p1 = normToPx(a.handle_out);
    QPointF p2 = normToPx(b.handle_in);
    QPointF p3 = normToPx(b.p);
    return evalCubic(p0,p1,p2,p3,t);
  };

  auto testSeg = [&](int i) {
    const int samples = 48;
    QPointF prev = evalSegPx(i, 0.0f);
    for (int s=1; s<=samples; ++s) {
      const float t = (float)s / (float)samples;
      QPointF cur = evalSegPx(i, t);

      QPointF v = cur - prev;
      QPointF w = mousePx - prev;
      const double vv = v.x()*v.x() + v.y()*v.y();
      double tt = 0.0;
      if (vv > 1e-9) tt = (w.x()*v.x() + w.y()*v.y()) / vv;
      tt = std::max(0.0, std::min(1.0, tt));
      QPointF proj = prev + v * tt;
      const double dx = proj.x() - mousePx.x();
      const double dy = proj.y() - mousePx.y();
      const double d2 = dx*dx + dy*dy;

      if (d2 < bestD2) {
        bestD2 = d2;
        bestSeg = i;
        bestT = (float)((s-1 + tt) / (double)samples);
      }
      prev = cur;
    }
  };

  for (int i=0; i<n-1; ++i) testSeg(i);
  if (m_active.closed) testSeg(n-1);

  if (outT) *outT = bestT;
  if (bestD2 > 20.0*20.0) return -1;
  return bestSeg;
}

void BezierPathEditorWidget::clampAnchor(int i) {
  if (i < 0 || i >= (int)m_active.anchors.size()) return;
  auto clampV = [&](cir::Vec2f& v) { v.x = clamp01(v.x); v.y = clamp01(v.y); };
  clampV(m_active.anchors[i].p);
  clampV(m_active.anchors[i].handle_in);
  clampV(m_active.anchors[i].handle_out);
}

void BezierPathEditorWidget::mousePressEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return;

  setFocus(Qt::MouseFocusReason);
  m_selected = hitTest(e->pos());
  m_dragging = (m_selected.type != HitType::None);

  if (m_dragging) {
    const auto& an = m_active.anchors[m_selected.anchorIndex];
    cir::Vec2f cur{};
    if (m_selected.type == HitType::Anchor) cur = an.p;
    else if (m_selected.type == HitType::HandleIn) cur = an.handle_in;
    else if (m_selected.type == HitType::HandleOut) cur = an.handle_out;

    cir::Vec2f mouseN = pxToNorm(e->pos());
    m_dragOffset = { cur.x - mouseN.x, cur.y - mouseN.y };
  }

  update();
}

void BezierPathEditorWidget::mouseMoveEvent(QMouseEvent* e) {
  if (!m_dragging) return;
  if (m_selected.type == HitType::None) return;
  if (m_selected.anchorIndex < 0 || m_selected.anchorIndex >= (int)m_active.anchors.size()) return;

  cir::Vec2f mouseN = pxToNorm(e->pos());
  mouseN.x = clamp01(mouseN.x + m_dragOffset.x);
  mouseN.y = clamp01(mouseN.y + m_dragOffset.y);

  auto& an = m_active.anchors[m_selected.anchorIndex];
  if (m_selected.type == HitType::Anchor) {
    cir::Vec2f din{ an.handle_in.x - an.p.x, an.handle_in.y - an.p.y };
    cir::Vec2f dout{ an.handle_out.x - an.p.x, an.handle_out.y - an.p.y };
    an.p = mouseN;
    an.handle_in = { an.p.x + din.x, an.p.y + din.y };
    an.handle_out = { an.p.x + dout.x, an.p.y + dout.y };
  } else if (m_selected.type == HitType::HandleIn) {
    an.handle_in = mouseN;
  } else if (m_selected.type == HitType::HandleOut) {
    an.handle_out = mouseN;
  }

  clampAnchor(m_selected.anchorIndex);
  emit pathChanged();
  update();
}

void BezierPathEditorWidget::mouseReleaseEvent(QMouseEvent* e) {
  if (e->button() == Qt::LeftButton) m_dragging = false;
}

void BezierPathEditorWidget::mouseDoubleClickEvent(QMouseEvent* e) {
  if (e->button() != Qt::LeftButton) return;

  float t=0.0f;
  int seg = findNearestSegment(e->pos(), &t);
  if (seg < 0) return;

  const int n = (int)m_active.anchors.size();
  if (n < 2) return;

  const auto& a = m_active.anchors[seg];
  const auto& b = m_active.anchors[(seg+1) % n];

  QPointF p0(a.p.x, a.p.y);
  QPointF p1(a.handle_out.x, a.handle_out.y);
  QPointF p2(b.handle_in.x, b.handle_in.y);
  QPointF p3(b.p.x, b.p.y);

  QPointF pt = evalCubic(p0,p1,p2,p3,t);
  QPointF d  = evalCubicDeriv(p0,p1,p2,p3,t);
  double len = std::sqrt(d.x()*d.x() + d.y()*d.y());
  QPointF dir = (len > 1e-9) ? (d / len) : QPointF(1,0);

  const float hlen = 0.05f;
  cir::BezierAnchor an;
  an.p = { clamp01((float)pt.x()), clamp01((float)pt.y()) };
  an.handle_in  = { clamp01(an.p.x - (float)dir.x()*hlen), clamp01(an.p.y - (float)dir.y()*hlen) };
  an.handle_out = { clamp01(an.p.x + (float)dir.x()*hlen), clamp01(an.p.y + (float)dir.y()*hlen) };

  int insertPos = seg + 1;
  if (!m_active.closed && insertPos >= n) insertPos = n;
  m_active.anchors.insert(m_active.anchors.begin() + insertPos, an);

  m_selected = {HitType::Anchor, insertPos};
  emit pathChanged();
  update();
}

void BezierPathEditorWidget::keyPressEvent(QKeyEvent* e) {
  if ((e->key() == Qt::Key_Delete || e->key() == Qt::Key_Backspace) &&
      m_selected.type == HitType::Anchor &&
      m_selected.anchorIndex >= 0 &&
      m_selected.anchorIndex < (int)m_active.anchors.size()) {

    if (m_active.anchors.size() <= 3) return; // keep minimum polygon
    m_active.anchors.erase(m_active.anchors.begin() + m_selected.anchorIndex);
    m_selected = {};
    emit pathChanged();
    update();
    return;
  }
  QWidget::keyPressEvent(e);
}

} // namespace calib_ui
