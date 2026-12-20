#pragma once
#include <QWidget>
#include <QImage>
#include <QPointF>
#include <QRectF>
#include <QSize>
#include <QString>
#include <cir/Mesh.hpp>
#include <cir/Types.hpp>

class QCheckBox;
class QDoubleSpinBox;
class QSpinBox;
class QPushButton;
class QLabel;
class QComboBox;
class QTimer;
class QPainter;

namespace calib_ui {

// Phase 5: manual mesh editor (output warp by moving vertex positions).
// - Shows grid
// - Drag points
// - Optional snap
// - Constrain (monotonic) to avoid triangle flips
// - Laplacian smoothing (interior vertices)
class MeshEditorWidget : public QWidget {
  Q_OBJECT
public:
  explicit MeshEditorWidget(QWidget* parent = nullptr);

  void setMesh(const cir::Mesh& mesh);
  void setSurfaceInfo(const cir::Surface& surface, int outputW, int outputH);
  void applyMeshResolution(int newW, int newH);
  cir::Mesh mesh() const { return m_mesh; }

signals:
  void meshChanged();

  void meshChangedLive(int vertexIndex);  // اضافه شد - emit می‌شود در حین drag


protected:
  void paintEvent(QPaintEvent* e) override;
  void mousePressEvent(QMouseEvent* e) override;
  void mouseMoveEvent(QMouseEvent* e) override;
  void mouseReleaseEvent(QMouseEvent* e) override;

private slots:
  void onResetPos();
  void onResetUV();
  void onSmooth();
  void onLoadWeightMap();
  void onClearWeightMap();
  void onToggleLockEdges(int state);
  void onCoarseGridChanged();
  void onToggleEditMode(int idx);
  void onClearPins();
  void onApplyMeshResolution();
  void onUseSuggestedResolution();
  void onMeshResolutionEdited();
  void onShowDiagnostics();
  void onScanOverlayChanged();

private:
  QRectF viewportRect() const;
  QPointF posToPixel(float ndcX, float ndcY) const;
  void pixelToPos(const QPointF& px, float& outX, float& outY) const;

  void applyConstraints(cir::Mesh& mesh, int vx, int vy, float& x, float& y) const;
  void applySnap(float& x, float& y) const;
  bool isBoundary(const cir::Mesh& mesh, int vx, int vy) const;
  bool isPinned(int idx, int vx, int vy) const;

  void rebuildDefaults(); // based on current grid size
  void rebuildCoarseState();
  void applyCoarseDeformation();
  void refreshResiduals();
  void refreshResidualForVertex(int idx);

  int findNearestVertex(const cir::Mesh& mesh, const QPointF& mousePx, float radiusPx) const;
  QPointF samplePosFromMesh(const cir::Mesh& mesh, float u, float v) const;
  float weightForVertex(const cir::MeshVertex& v) const;
  void ensurePinStorage();
  void applyEdgePinning();
  bool editingCoarse() const;
  QSize suggestedMeshResolution() const;
  void updateSurfaceUi();
  QString diagnosticForVertex(const cir::Mesh& mesh, int idx, bool coarse) const;
  void setDiagnosticText(const QString& text);
  void drawScanOverlay(QPainter& p, const QRectF& viewport) const;

  cir::Mesh m_mesh{};
  cir::Mesh m_defaultMesh{};
  cir::Mesh m_coarseMesh{};
  std::vector<QPointF> m_fineResiduals; // fine - coarse

  int m_activeIndex = -1;
  bool m_activeOnCoarse = false;
  bool m_dragging = false;

  // UI controls
  QWidget* m_viewport = nullptr;
  QCheckBox* m_constrain = nullptr;
  QCheckBox* m_snap = nullptr;
  QDoubleSpinBox* m_snapStep = nullptr;

  QSpinBox* m_smoothIters = nullptr;
  QDoubleSpinBox* m_smoothLambda = nullptr;
  QCheckBox* m_preserveBoundary = nullptr;

  QPushButton* m_btnResetPos = nullptr;
  QPushButton* m_btnResetUV = nullptr;
  QPushButton* m_btnSmooth = nullptr;
  QPushButton* m_btnClearPins = nullptr;
  QPushButton* m_btnDiagnostics = nullptr;

  QCheckBox* m_lockEdges = nullptr;

  QPushButton* m_btnLoadWeights = nullptr;
  QPushButton* m_btnClearWeights = nullptr;
  QLabel* m_weightInfo = nullptr;

  QComboBox* m_editMode = nullptr;
  QSpinBox* m_coarseW = nullptr;
  QSpinBox* m_coarseH = nullptr;
  QCheckBox* m_showCoarse = nullptr;
  QCheckBox* m_scanOverlay = nullptr;
  QComboBox* m_scanPattern = nullptr;
  QComboBox* m_scanSweepAxis = nullptr;
  QSpinBox* m_scanSpacing = nullptr;
  QSpinBox* m_scanSweepWidth = nullptr;
  QDoubleSpinBox* m_scanOpacity = nullptr;
  QCheckBox* m_scanAnimate = nullptr;
  QSpinBox* m_scanSpeed = nullptr;

  QLabel* m_surfaceTypeLabel = nullptr;
  QLabel* m_surfaceSuggestLabel = nullptr;
  QSpinBox* m_meshResW = nullptr;
  QSpinBox* m_meshResH = nullptr;
  QPushButton* m_meshResApply = nullptr;
  QPushButton* m_meshResSuggested = nullptr;

  QLabel* m_info = nullptr;
  QLabel* m_diagInfo = nullptr;

  // Editing metadata
  std::vector<bool> m_pinned;
  std::vector<bool> m_autoEdgePins;
  QImage m_weightMap;
  bool m_hasWeightMap = false;
  QString m_weightPath;

  cir::SurfaceType m_surfaceType = cir::SurfaceType::Flat;
  int m_outputW = 0;
  int m_outputH = 0;
  bool m_meshResUserEdited = false;
  int m_lastSuggestedW = 0;
  int m_lastSuggestedH = 0;
  QTimer* m_scanTimer = nullptr;
  int m_scanPhase = 0;
};

} // namespace calib_ui
