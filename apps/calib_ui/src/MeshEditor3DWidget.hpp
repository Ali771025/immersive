#pragma once

#include <QOpenGLWidget>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLFunctions_3_2_Core>
#include <QVector3D>
#include <QVector2D>
#include <QMatrix4x4>
#include <QPoint>
#include <QPointF>

#include <vector>

#include <cir/Mesh.hpp>
#include <cir/Types.hpp>

namespace calib_ui {

class MeshEditor3DWidget : public QOpenGLWidget, protected QOpenGLFunctions_3_2_Core {
  Q_OBJECT
public:
  explicit MeshEditor3DWidget(QWidget* parent = nullptr);
  ~MeshEditor3DWidget() override;

  void setMesh(const cir::Mesh& mesh);
  void setSurface(const cir::Surface& surface);
  const cir::Mesh& mesh() const { return m_mesh; }

signals:
  void meshEdited(const cir::Mesh& mesh);

protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;

  void mousePressEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;
  void wheelEvent(QWheelEvent* e) override;

private:
  struct SurfaceVertex {
    QVector3D pos;
    QVector2D uv;
  };

  struct Ray {
    QVector3D origin;
    QVector3D dir;
  };

  struct Hit {
    bool hit = false;
    float t = 0.0f;
    QVector2D uv;
  };

  struct Tri {
    QVector3D p0;
    QVector3D p1;
    QVector3D p2;
    QVector2D uv0;
    QVector2D uv1;
    QVector2D uv2;
    QVector3D center;
    QVector3D bmin;
    QVector3D bmax;
  };

  struct BvhNode {
    QVector3D bmin;
    QVector3D bmax;
    int left = -1;
    int right = -1;
    int start = 0;
    int count = 0;
    bool leaf = false;
  };

  void buildSurfaceMesh();
  void rebuildSurfaceBuffers();
  void rebuildMeshBuffers();

  QVector3D surfaceFromUV(const QVector2D& uv) const;
  QVector2D uvFromPos(float posX, float posY) const;

  QMatrix4x4 viewMatrix() const;
  QMatrix4x4 projectionMatrix() const;
  Ray makeRay(const QPoint& p) const;
  QPointF projectToScreen(const QVector3D& pos) const;

  int pickVertex(const QPoint& p) const;
  Hit raycastSurface(const Ray& ray) const;

  bool intersectRayAabb(const Ray& ray, const QVector3D& bmin, const QVector3D& bmax, float& tmin, float& tmax) const;
  bool intersectRayTri(const Ray& ray, const Tri& tri, float& t, float& u, float& v) const;

  int buildBvhNode(int start, int count);
  void computeNodeBounds(int start, int count, QVector3D& outMin, QVector3D& outMax) const;

  void resetCameraToSurface();

  cir::Mesh m_mesh{};
  cir::Surface m_surface{};

  std::vector<SurfaceVertex> m_surfaceVerts;
  std::vector<uint32_t> m_surfaceIndices;
  std::vector<Tri> m_surfaceTris;
  std::vector<int> m_triOrder;
  std::vector<BvhNode> m_bvh;

  std::vector<QVector3D> m_meshPoints;
  std::vector<QVector3D> m_meshLines;

  bool m_glReady = false;
  QOpenGLShaderProgram m_prog;
  QOpenGLVertexArrayObject m_surfaceVao;
  QOpenGLBuffer m_surfaceVbo;
  QOpenGLBuffer m_surfaceIbo;
  QOpenGLVertexArrayObject m_linesVao;
  QOpenGLBuffer m_linesVbo;
  QOpenGLVertexArrayObject m_pointsVao;
  QOpenGLBuffer m_pointsVbo;

  int m_activeIndex = -1;
  bool m_dragging = false;
  bool m_orbiting = false;
  bool m_panning = false;
  QPoint m_lastMouse;

  float m_camYaw = 20.0f;
  float m_camPitch = -15.0f;
  float m_camDistance = 4.0f;
  QVector3D m_camTarget{0.0f, 0.0f, 0.0f};
};

} // namespace calib_ui
