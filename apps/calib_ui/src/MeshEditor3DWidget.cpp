#include "MeshEditor3DWidget.hpp"

#include <QMouseEvent>
#include <QWheelEvent>
#include <QVector4D>
#include <QOpenGLContext>
#include <algorithm>
#include <cmath>

namespace calib_ui {

static constexpr float kPi = 3.1415926535f;

static float degToRad(float deg) { return deg * kPi / 180.0f; }

static float comp3(const QVector3D& v, int axis) {
  return axis == 0 ? v.x() : (axis == 1 ? v.y() : v.z());
}

MeshEditor3DWidget::MeshEditor3DWidget(QWidget* parent)
  : QOpenGLWidget(parent),
    m_surfaceVbo(QOpenGLBuffer::VertexBuffer),
    m_surfaceIbo(QOpenGLBuffer::IndexBuffer),
    m_linesVbo(QOpenGLBuffer::VertexBuffer),
    m_pointsVbo(QOpenGLBuffer::VertexBuffer) {
  setMouseTracking(true);
  setMinimumSize(320, 240);
}

MeshEditor3DWidget::~MeshEditor3DWidget() {
  if (!m_glReady) return;
  makeCurrent();
  m_surfaceVao.destroy();
  m_surfaceVbo.destroy();
  m_surfaceIbo.destroy();
  m_linesVao.destroy();
  m_linesVbo.destroy();
  m_pointsVao.destroy();
  m_pointsVbo.destroy();
  m_prog.removeAllShaders();
  doneCurrent();
}

void MeshEditor3DWidget::setMesh(const cir::Mesh& mesh) {
  m_mesh = mesh;
  m_activeIndex = -1;
  m_dragging = false;
  rebuildMeshBuffers();
  update();
}

void MeshEditor3DWidget::setSurface(const cir::Surface& surface) {
  m_surface = surface;
  m_activeIndex = -1;
  m_dragging = false;
  buildSurfaceMesh();
  rebuildSurfaceBuffers();
  rebuildMeshBuffers();
  resetCameraToSurface();
  update();
}

void MeshEditor3DWidget::initializeGL() {
  initializeOpenGLFunctions();
  glEnable(GL_DEPTH_TEST);
  glEnable(GL_PROGRAM_POINT_SIZE);

  const bool isGles = QOpenGLContext::currentContext() &&
                      QOpenGLContext::currentContext()->isOpenGLES();
  const char* vsSrc = isGles ? R"(
#version 320 es
precision highp float;
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
uniform float uPointSize;
void main() {
  gl_Position = uMVP * vec4(aPos, 1.0);
  gl_PointSize = uPointSize;
}
)" : R"(
#version 330 core
layout(location=0) in vec3 aPos;
uniform mat4 uMVP;
uniform float uPointSize;
void main() {
  gl_Position = uMVP * vec4(aPos, 1.0);
  gl_PointSize = uPointSize;
}
)";
  const char* fsSrc = isGles ? R"(
#version 320 es
precision highp float;
uniform vec4 uColor;
out vec4 fragColor;
void main() {
  fragColor = uColor;
}
)" : R"(
#version 330 core
uniform vec4 uColor;
out vec4 fragColor;
void main() {
  fragColor = uColor;
}
)";

  m_prog.create();
  if (!m_prog.addShaderFromSourceCode(QOpenGLShader::Vertex, vsSrc)) return;
  if (!m_prog.addShaderFromSourceCode(QOpenGLShader::Fragment, fsSrc)) return;
  if (!m_prog.link()) return;

  m_surfaceVao.create();
  m_surfaceVbo.create();
  m_surfaceIbo.create();
  m_linesVao.create();
  m_linesVbo.create();
  m_pointsVao.create();
  m_pointsVbo.create();

  m_glReady = true;

  rebuildSurfaceBuffers();
  rebuildMeshBuffers();
}

void MeshEditor3DWidget::resizeGL(int w, int h) {
  glViewport(0, 0, w, h);
}

QMatrix4x4 MeshEditor3DWidget::projectionMatrix() const {
  QMatrix4x4 proj;
  const float aspect = (height() > 0) ? float(width()) / float(height()) : 1.0f;
  proj.perspective(45.0f, aspect, 0.01f, 200.0f);
  return proj;
}

QMatrix4x4 MeshEditor3DWidget::viewMatrix() const {
  const float yaw = degToRad(m_camYaw);
  const float pitch = degToRad(m_camPitch);
  QVector3D dir(std::cos(pitch) * std::sin(yaw),
                std::sin(pitch),
                std::cos(pitch) * std::cos(yaw));
  QVector3D pos = m_camTarget + dir * m_camDistance;
  QMatrix4x4 view;
  view.lookAt(pos, m_camTarget, QVector3D(0.0f, 1.0f, 0.0f));
  return view;
}

QPointF MeshEditor3DWidget::projectToScreen(const QVector3D& pos) const {
  QMatrix4x4 mvp = projectionMatrix() * viewMatrix();
  QVector4D clip = mvp * QVector4D(pos, 1.0f);
  if (std::fabs(clip.w()) < 1e-6f) return QPointF(-1.0, -1.0);
  float ndcX = clip.x() / clip.w();
  float ndcY = clip.y() / clip.w();
  float sx = (ndcX * 0.5f + 0.5f) * width();
  float sy = (1.0f - (ndcY * 0.5f + 0.5f)) * height();
  return QPointF(sx, sy);
}

MeshEditor3DWidget::Ray MeshEditor3DWidget::makeRay(const QPoint& p) const {
  if (width() <= 1 || height() <= 1) {
    return {QVector3D(0, 0, 0), QVector3D(0, 0, -1)};
  }
  QMatrix4x4 inv = (projectionMatrix() * viewMatrix()).inverted();
  float ndcX = (2.0f * p.x() / float(width())) - 1.0f;
  float ndcY = 1.0f - (2.0f * p.y() / float(height()));
  QVector4D nearP = inv * QVector4D(ndcX, ndcY, -1.0f, 1.0f);
  QVector4D farP = inv * QVector4D(ndcX, ndcY, 1.0f, 1.0f);
  if (std::fabs(nearP.w()) > 1e-6f) nearP /= nearP.w();
  if (std::fabs(farP.w()) > 1e-6f) farP /= farP.w();
  QVector3D o = nearP.toVector3D();
  QVector3D d = (farP.toVector3D() - o).normalized();
  return {o, d};
}

QVector2D MeshEditor3DWidget::uvFromPos(float posX, float posY) const {
  float s = posX * 0.5f + 0.5f;
  float t = 1.0f - (posY * 0.5f + 0.5f);
  return QVector2D(std::clamp(s, 0.0f, 1.0f), std::clamp(t, 0.0f, 1.0f));
}

QVector3D MeshEditor3DWidget::surfaceFromUV(const QVector2D& uv) const {
  const float s = std::clamp(uv.x(), 0.0f, 1.0f);
  const float t = std::clamp(uv.y(), 0.0f, 1.0f);

  if (m_surface.type == cir::SurfaceType::Cylinder) {
    const float arc = degToRad((float)m_surface.arc_deg);
    const float angle = (s - 0.5f) * arc;
    const float r = (float)m_surface.radius_m;
    const float x = r * std::sin(angle);
    const float z = r * std::cos(angle);
    const float y = (0.5f - t) * (float)m_surface.height_m;
    return QVector3D(x, y, z);
  }

  if (m_surface.type == cir::SurfaceType::Spherical || m_surface.type == cir::SurfaceType::Dome) {
    const float az = degToRad((float)m_surface.azimuth_deg);
    const float el = degToRad((float)m_surface.elevation_deg);
    const float azAngle = (s - 0.5f) * az;
    const float elAngle = (0.5f - t) * el;
    const float r = (float)m_surface.radius_m;
    const float x = r * std::sin(azAngle) * std::cos(elAngle);
    const float y = r * std::sin(elAngle);
    const float z = r * std::cos(azAngle) * std::cos(elAngle);
    return QVector3D(x, y, z);
  }

  const float w = (float)m_surface.width_m;
  const float h = (float)m_surface.height_m;
  const float x = (s - 0.5f) * w;
  const float y = (0.5f - t) * h;
  return QVector3D(x, y, 0.0f);
}

void MeshEditor3DWidget::buildSurfaceMesh() {
  const int resW = 64;
  const int resH = 36;
  m_surfaceVerts.clear();
  m_surfaceIndices.clear();

  m_surfaceVerts.reserve((size_t)resW * (size_t)resH);
  for (int y = 0; y < resH; ++y) {
    for (int x = 0; x < resW; ++x) {
      float s = (float)x / (float)(resW - 1);
      float t = (float)y / (float)(resH - 1);
      QVector2D uv(s, t);
      m_surfaceVerts.push_back({surfaceFromUV(uv), uv});
    }
  }

  m_surfaceIndices.reserve((size_t)(resW - 1) * (size_t)(resH - 1) * 6);
  for (int y = 0; y < resH - 1; ++y) {
    for (int x = 0; x < resW - 1; ++x) {
      uint32_t i0 = (uint32_t)(y * resW + x);
      uint32_t i1 = (uint32_t)(y * resW + (x + 1));
      uint32_t i2 = (uint32_t)((y + 1) * resW + x);
      uint32_t i3 = (uint32_t)((y + 1) * resW + (x + 1));
      m_surfaceIndices.push_back(i0);
      m_surfaceIndices.push_back(i2);
      m_surfaceIndices.push_back(i1);
      m_surfaceIndices.push_back(i1);
      m_surfaceIndices.push_back(i2);
      m_surfaceIndices.push_back(i3);
    }
  }

  m_surfaceTris.clear();
  m_surfaceTris.reserve(m_surfaceIndices.size() / 3);
  for (size_t i = 0; i + 2 < m_surfaceIndices.size(); i += 3) {
    uint32_t i0 = m_surfaceIndices[i];
    uint32_t i1 = m_surfaceIndices[i + 1];
    uint32_t i2 = m_surfaceIndices[i + 2];
    const auto& v0 = m_surfaceVerts[i0];
    const auto& v1 = m_surfaceVerts[i1];
    const auto& v2 = m_surfaceVerts[i2];
    Tri tri;
    tri.p0 = v0.pos;
    tri.p1 = v1.pos;
    tri.p2 = v2.pos;
    tri.uv0 = v0.uv;
    tri.uv1 = v1.uv;
    tri.uv2 = v2.uv;
    tri.center = (tri.p0 + tri.p1 + tri.p2) / 3.0f;
    tri.bmin = QVector3D(std::min({tri.p0.x(), tri.p1.x(), tri.p2.x()}),
                         std::min({tri.p0.y(), tri.p1.y(), tri.p2.y()}),
                         std::min({tri.p0.z(), tri.p1.z(), tri.p2.z()}));
    tri.bmax = QVector3D(std::max({tri.p0.x(), tri.p1.x(), tri.p2.x()}),
                         std::max({tri.p0.y(), tri.p1.y(), tri.p2.y()}),
                         std::max({tri.p0.z(), tri.p1.z(), tri.p2.z()}));
    m_surfaceTris.push_back(tri);
  }

  m_triOrder.resize(m_surfaceTris.size());
  for (size_t i = 0; i < m_surfaceTris.size(); ++i) m_triOrder[i] = (int)i;

  m_bvh.clear();
  if (!m_surfaceTris.empty()) {
    buildBvhNode(0, (int)m_surfaceTris.size());
  }
}

void MeshEditor3DWidget::rebuildSurfaceBuffers() {
  if (!m_glReady) return;
  if (m_surfaceVerts.empty() || m_surfaceIndices.empty()) return;

  std::vector<QVector3D> surfacePos;
  surfacePos.reserve(m_surfaceVerts.size());
  for (const auto& v : m_surfaceVerts) surfacePos.push_back(v.pos);

  m_prog.bind();
  {
    QOpenGLVertexArrayObject::Binder binder(&m_surfaceVao);
    m_surfaceVbo.bind();
    m_surfaceVbo.setUsagePattern(QOpenGLBuffer::StaticDraw);
    m_surfaceVbo.allocate(surfacePos.data(), (int)(surfacePos.size() * sizeof(QVector3D)));
    m_surfaceIbo.bind();
    m_surfaceIbo.setUsagePattern(QOpenGLBuffer::StaticDraw);
    m_surfaceIbo.allocate(m_surfaceIndices.data(), (int)(m_surfaceIndices.size() * sizeof(uint32_t)));
    m_prog.enableAttributeArray(0);
    m_prog.setAttributeBuffer(0, GL_FLOAT, 0, 3, sizeof(QVector3D));
  }
  m_prog.release();
}

void MeshEditor3DWidget::rebuildMeshBuffers() {
  m_meshPoints.clear();
  m_meshLines.clear();

  if (m_mesh.Valid()) {
    m_meshPoints.resize(m_mesh.vertices.size());
    for (int y = 0; y < m_mesh.grid_h; ++y) {
      for (int x = 0; x < m_mesh.grid_w; ++x) {
        int idx = y * m_mesh.grid_w + x;
        const auto& v = m_mesh.vertices[(size_t)idx];
        QVector2D uv = uvFromPos(v.pos_x, v.pos_y);
        m_meshPoints[(size_t)idx] = surfaceFromUV(uv);
      }
    }

    for (int y = 0; y < m_mesh.grid_h; ++y) {
      for (int x = 0; x < m_mesh.grid_w - 1; ++x) {
        int i0 = y * m_mesh.grid_w + x;
        int i1 = y * m_mesh.grid_w + (x + 1);
        m_meshLines.push_back(m_meshPoints[(size_t)i0]);
        m_meshLines.push_back(m_meshPoints[(size_t)i1]);
      }
    }
    for (int x = 0; x < m_mesh.grid_w; ++x) {
      for (int y = 0; y < m_mesh.grid_h - 1; ++y) {
        int i0 = y * m_mesh.grid_w + x;
        int i1 = (y + 1) * m_mesh.grid_w + x;
        m_meshLines.push_back(m_meshPoints[(size_t)i0]);
        m_meshLines.push_back(m_meshPoints[(size_t)i1]);
      }
    }
  }

  if (!m_glReady) return;

  m_prog.bind();
  {
    QOpenGLVertexArrayObject::Binder binder(&m_linesVao);
    m_linesVbo.bind();
    m_linesVbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_linesVbo.allocate(m_meshLines.data(), (int)(m_meshLines.size() * sizeof(QVector3D)));
    m_prog.enableAttributeArray(0);
    m_prog.setAttributeBuffer(0, GL_FLOAT, 0, 3, sizeof(QVector3D));
  }
  {
    QOpenGLVertexArrayObject::Binder binder(&m_pointsVao);
    m_pointsVbo.bind();
    m_pointsVbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    m_pointsVbo.allocate(m_meshPoints.data(), (int)(m_meshPoints.size() * sizeof(QVector3D)));
    m_prog.enableAttributeArray(0);
    m_prog.setAttributeBuffer(0, GL_FLOAT, 0, 3, sizeof(QVector3D));
  }
  m_prog.release();
}

void MeshEditor3DWidget::paintGL() {
  glClearColor(0.06f, 0.07f, 0.08f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);

  if (!m_glReady) return;
  if (m_surfaceVerts.empty()) return;

  QMatrix4x4 mvp = projectionMatrix() * viewMatrix();

  m_prog.bind();
  m_prog.setUniformValue("uMVP", mvp);

  // Surface
  m_prog.setUniformValue("uColor", QVector4D(0.18f, 0.19f, 0.21f, 1.0f));
  m_prog.setUniformValue("uPointSize", 1.0f);
  {
    QOpenGLVertexArrayObject::Binder binder(&m_surfaceVao);
    glDrawElements(GL_TRIANGLES, (GLsizei)m_surfaceIndices.size(), GL_UNSIGNED_INT, nullptr);
  }

  // Mesh lines
  if (!m_meshLines.empty()) {
    m_prog.setUniformValue("uColor", QVector4D(0.2f, 0.8f, 0.85f, 0.9f));
    m_prog.setUniformValue("uPointSize", 1.0f);
    QOpenGLVertexArrayObject::Binder binder(&m_linesVao);
    glDrawArrays(GL_LINES, 0, (GLsizei)m_meshLines.size());
  }

  // Mesh points
  if (!m_meshPoints.empty()) {
    m_prog.setUniformValue("uColor", QVector4D(1.0f, 0.9f, 0.3f, 1.0f));
    m_prog.setUniformValue("uPointSize", 6.0f);
    QOpenGLVertexArrayObject::Binder binder(&m_pointsVao);
    glDrawArrays(GL_POINTS, 0, (GLsizei)m_meshPoints.size());

    if (m_activeIndex >= 0 && m_activeIndex < (int)m_meshPoints.size()) {
      m_prog.setUniformValue("uColor", QVector4D(1.0f, 0.45f, 0.35f, 1.0f));
      m_prog.setUniformValue("uPointSize", 9.0f);
      glDrawArrays(GL_POINTS, m_activeIndex, 1);
    }
  }

  m_prog.release();
}

int MeshEditor3DWidget::pickVertex(const QPoint& p) const {
  if (!m_mesh.Valid()) return -1;
  const float radius = 10.0f * devicePixelRatioF();
  float bestD2 = radius * radius;
  int best = -1;
  for (size_t i = 0; i < m_meshPoints.size(); ++i) {
    QPointF s = projectToScreen(m_meshPoints[i]);
    float dx = (float)(s.x() - p.x());
    float dy = (float)(s.y() - p.y());
    float d2 = dx * dx + dy * dy;
    if (d2 < bestD2) {
      bestD2 = d2;
      best = (int)i;
    }
  }
  return best;
}

bool MeshEditor3DWidget::intersectRayAabb(const Ray& ray, const QVector3D& bmin, const QVector3D& bmax,
                                          float& tmin, float& tmax) const {
  tmin = -1e9f;
  tmax = 1e9f;
  for (int i = 0; i < 3; ++i) {
    float origin = comp3(ray.origin, i);
    float dir = comp3(ray.dir, i);
    float minv = comp3(bmin, i);
    float maxv = comp3(bmax, i);
    if (std::fabs(dir) < 1e-6f) {
      if (origin < minv || origin > maxv) return false;
      continue;
    }
    float inv = 1.0f / dir;
    float t1 = (minv - origin) * inv;
    float t2 = (maxv - origin) * inv;
    if (t1 > t2) std::swap(t1, t2);
    tmin = std::max(tmin, t1);
    tmax = std::min(tmax, t2);
    if (tmin > tmax) return false;
  }
  return true;
}

bool MeshEditor3DWidget::intersectRayTri(const Ray& ray, const Tri& tri, float& t, float& u, float& v) const {
  const QVector3D e1 = tri.p1 - tri.p0;
  const QVector3D e2 = tri.p2 - tri.p0;
  const QVector3D pvec = QVector3D::crossProduct(ray.dir, e2);
  const float det = QVector3D::dotProduct(e1, pvec);
  if (std::fabs(det) < 1e-7f) return false;
  const float invDet = 1.0f / det;
  const QVector3D tvec = ray.origin - tri.p0;
  u = QVector3D::dotProduct(tvec, pvec) * invDet;
  if (u < 0.0f || u > 1.0f) return false;
  const QVector3D qvec = QVector3D::crossProduct(tvec, e1);
  v = QVector3D::dotProduct(ray.dir, qvec) * invDet;
  if (v < 0.0f || u + v > 1.0f) return false;
  t = QVector3D::dotProduct(e2, qvec) * invDet;
  return t > 0.0f;
}

void MeshEditor3DWidget::computeNodeBounds(int start, int count, QVector3D& outMin, QVector3D& outMax) const {
  outMin = QVector3D(1e9f, 1e9f, 1e9f);
  outMax = QVector3D(-1e9f, -1e9f, -1e9f);
  for (int i = 0; i < count; ++i) {
    const Tri& tri = m_surfaceTris[(size_t)m_triOrder[(size_t)start + i]];
    outMin.setX(std::min(outMin.x(), tri.bmin.x()));
    outMin.setY(std::min(outMin.y(), tri.bmin.y()));
    outMin.setZ(std::min(outMin.z(), tri.bmin.z()));
    outMax.setX(std::max(outMax.x(), tri.bmax.x()));
    outMax.setY(std::max(outMax.y(), tri.bmax.y()));
    outMax.setZ(std::max(outMax.z(), tri.bmax.z()));
  }
}

int MeshEditor3DWidget::buildBvhNode(int start, int count) {
  BvhNode node;
  computeNodeBounds(start, count, node.bmin, node.bmax);
  int nodeIndex = (int)m_bvh.size();
  m_bvh.push_back(node);

  if (count <= 12) {
    m_bvh[nodeIndex].leaf = true;
    m_bvh[nodeIndex].start = start;
    m_bvh[nodeIndex].count = count;
    return nodeIndex;
  }

  QVector3D ext = node.bmax - node.bmin;
  int axis = 0;
  if (ext.y() > ext.x()) axis = 1;
  if (ext.z() > comp3(ext, axis)) axis = 2;

  int mid = start + count / 2;
  std::nth_element(m_triOrder.begin() + start, m_triOrder.begin() + mid, m_triOrder.begin() + start + count,
                   [&](int a, int b) {
                     const float ca = comp3(m_surfaceTris[(size_t)a].center, axis);
                     const float cb = comp3(m_surfaceTris[(size_t)b].center, axis);
                     return ca < cb;
                   });

  m_bvh[nodeIndex].left = buildBvhNode(start, mid - start);
  m_bvh[nodeIndex].right = buildBvhNode(mid, start + count - mid);
  return nodeIndex;
}

MeshEditor3DWidget::Hit MeshEditor3DWidget::raycastSurface(const Ray& ray) const {
  Hit best;
  best.t = 1e9f;
  if (m_bvh.empty()) return best;

  std::vector<int> stack;
  stack.push_back(0);
  while (!stack.empty()) {
    int nodeIdx = stack.back();
    stack.pop_back();
    const BvhNode& node = m_bvh[(size_t)nodeIdx];
    float tmin = 0.0f;
    float tmax = 0.0f;
    if (!intersectRayAabb(ray, node.bmin, node.bmax, tmin, tmax)) continue;
    if (tmin > best.t) continue;
    if (node.leaf) {
      for (int i = 0; i < node.count; ++i) {
        const Tri& tri = m_surfaceTris[(size_t)m_triOrder[(size_t)node.start + i]];
        float t = 0.0f;
        float u = 0.0f;
        float v = 0.0f;
        if (!intersectRayTri(ray, tri, t, u, v)) continue;
        if (t < best.t) {
          const float w = 1.0f - u - v;
          QVector2D uv = tri.uv0 * w + tri.uv1 * u + tri.uv2 * v;
          best.hit = true;
          best.t = t;
          best.uv = uv;
        }
      }
    } else {
      if (node.left >= 0) stack.push_back(node.left);
      if (node.right >= 0) stack.push_back(node.right);
    }
  }
  return best;
}

void MeshEditor3DWidget::resetCameraToSurface() {
  if (m_surfaceVerts.empty()) return;
  QVector3D bmin(1e9f, 1e9f, 1e9f);
  QVector3D bmax(-1e9f, -1e9f, -1e9f);
  for (const auto& v : m_surfaceVerts) {
    bmin.setX(std::min(bmin.x(), v.pos.x()));
    bmin.setY(std::min(bmin.y(), v.pos.y()));
    bmin.setZ(std::min(bmin.z(), v.pos.z()));
    bmax.setX(std::max(bmax.x(), v.pos.x()));
    bmax.setY(std::max(bmax.y(), v.pos.y()));
    bmax.setZ(std::max(bmax.z(), v.pos.z()));
  }
  m_camTarget = (bmin + bmax) * 0.5f;
  QVector3D ext = bmax - bmin;
  float maxDim = std::max({ext.x(), ext.y(), ext.z()});
  m_camDistance = std::max(1.0f, maxDim * 1.6f);
}

void MeshEditor3DWidget::mousePressEvent(QMouseEvent* e) {
  if (e->button() == Qt::LeftButton) {
    m_activeIndex = pickVertex(e->pos());
    m_dragging = (m_activeIndex >= 0);
    if (m_dragging) {
      grabMouse();
    }
  } else if (e->button() == Qt::RightButton) {
    m_orbiting = true;
  } else if (e->button() == Qt::MiddleButton) {
    m_panning = true;
  }
  m_lastMouse = e->pos();
}

void MeshEditor3DWidget::mouseMoveEvent(QMouseEvent* e) {
  const QPoint delta = e->pos() - m_lastMouse;
  m_lastMouse = e->pos();

  if (m_dragging && m_activeIndex >= 0 && m_mesh.Valid()) {
    Ray ray = makeRay(e->pos());
    Hit hit = raycastSurface(ray);
    if (hit.hit) {
      float posX = hit.uv.x() * 2.0f - 1.0f;
      float posY = 1.0f - hit.uv.y() * 2.0f;
      m_mesh.vertices[(size_t)m_activeIndex].pos_x = std::clamp(posX, -1.0f, 1.0f);
      m_mesh.vertices[(size_t)m_activeIndex].pos_y = std::clamp(posY, -1.0f, 1.0f);
      rebuildMeshBuffers();
      emit meshEdited(m_mesh);
      update();
    }
    return;
  }

  if (m_orbiting) {
    m_camYaw += delta.x() * 0.4f;
    m_camPitch += delta.y() * 0.3f;
    m_camPitch = std::clamp(m_camPitch, -80.0f, 80.0f);
    update();
    return;
  }

  if (m_panning) {
    QMatrix4x4 view = viewMatrix();
    QVector3D right(view(0, 0), view(1, 0), view(2, 0));
    QVector3D up(view(0, 1), view(1, 1), view(2, 1));
    float scale = m_camDistance * 0.0025f;
    m_camTarget -= right * (delta.x() * scale);
    m_camTarget += up * (delta.y() * scale);
    update();
  }
}

void MeshEditor3DWidget::mouseReleaseEvent(QMouseEvent* e) {
  if (e->button() == Qt::LeftButton) {
    m_dragging = false;
    releaseMouse();
  } else if (e->button() == Qt::RightButton) {
    m_orbiting = false;
  } else if (e->button() == Qt::MiddleButton) {
    m_panning = false;
  }
}

void MeshEditor3DWidget::wheelEvent(QWheelEvent* e) {
  const float delta = e->angleDelta().y() / 120.0f;
  m_camDistance *= std::pow(0.9f, delta);
  m_camDistance = std::clamp(m_camDistance, 0.2f, 200.0f);
  update();
}

} // namespace calib_ui
