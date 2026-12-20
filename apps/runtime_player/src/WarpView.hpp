#pragma once
#include <QOpenGLWidget>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLFunctions>
#include <QImage>
#include <memory>
#include <array>

#include <cir/Mesh.hpp>
#include <cir/video/GstVideoSource.hpp>

namespace runtime_player {

class WarpView : public QOpenGLWidget, protected QOpenGLFunctions {
  Q_OBJECT
public:
  explicit WarpView(QWidget* parent = nullptr);
  ~WarpView() override;

  void setMesh(const cir::Mesh& mesh);

  // Input
  void setTestPatternEnabled(bool enabled);
  void setVideoSource(std::shared_ptr<cir::video::GstVideoSource> src);
  void setForcePatternFallback(bool enabled);
  bool forcePatternFallback() const { return m_forcePatternFallback; }

  // Output-space textures
  void setBlendMask(const QImage& mask);  // grayscale or rgba acceptable
  void clearBlendMask();
  enum class BlendMode { Simple=0, MultiBand=1, Poisson=2 };
  void setBlendMode(BlendMode mode, float mbLowLod, float mbHighSharpness, float poissonMix);
  BlendMode blendMode() const { return m_blendMode; }
  float blendMbLowLod() const { return m_mbLowLod; }
  float blendMbHighSharpness() const { return m_mbHighSharpness; }
  float blendPoissonMix() const { return m_poissonMix; }

  void setBlackMask(const QImage& mask);
  void clearBlackMask();

  // Controls
  void setBlendGamma(float g);
  float blendGamma() const { return m_blendGamma; }

  void setBrightness(float b);
  float brightness() const { return m_brightness; }

  void setBlackLift(float lift);
  float blackLift() const { return m_blackLift; }

  // Phase 7: Photometric + Color correction
  void setGainMap(const QImage& gainMask, float gainMin, float gainMax, bool enabled=true);
  void clearGainMap();

  void setColorCorrection(const std::array<float,9>& M, const std::array<float,3>& offset, bool enabled=true);
  void clearColorCorrection();

  // Optional content-adaptive blend weighting.
  void setContentAdaptiveMap(const QImage& map, float strength, int mode);
  void clearContentAdaptiveMap();

  void setChannelEnabled(bool en);
  bool channelEnabled() const { return m_enabled; }

protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;
  void timerEvent(QTimerEvent* ev) override;

private:
  void ensureProgram();
  void ensureMeshGpu();
  void ensureStaticInputTexture(); // test pattern
  bool uploadVideoFrameIfNeeded();
  void ensureBlendTexture();
  void ensureBlackTexture();
  void ensureGainTexture();
  void ensureAdaptiveTexture();

  QImage makeTestPatternImage(int w, int h) const;

  // GL objects
  bool m_glReady = false;
  QOpenGLShaderProgram m_prog;
  QOpenGLVertexArrayObject m_vao;
  QOpenGLBuffer m_vbo;
  QOpenGLBuffer m_ibo;

  // Mesh data
  cir::Mesh m_mesh{};
  std::vector<uint32_t> m_indices;
  bool m_meshGpuReady = false;

  // Input texture
  GLuint m_inputTex = 0;
  int m_inputW = 0;
  int m_inputH = 0;
  bool m_inputIsHdr = false;
  bool m_useTestPattern = true;
  bool m_forcePatternFallback = false;
  bool m_inputFromVideo = false;
  std::weak_ptr<const cir::video::VideoFrame> m_uploadedFrame;

  std::shared_ptr<cir::video::GstVideoSource> m_video;

  // Blend/black textures (stored in output space)
  GLuint m_blendTex = 0;
  GLuint m_blackTex = 0;
  GLuint m_gainTex = 0;
  GLuint m_adaptiveTex = 0;
  bool m_hasBlendMask = false;
  bool m_hasBlackMask = false;
  bool m_hasGainMap = false;
  bool m_hasAdaptive = false;
  QImage m_blendImg;
  QImage m_blackImg;
  QImage m_gainImg;
  QImage m_adaptiveImg;

  float m_gainMin = 0.6f;
  float m_gainMax = 1.4f;
  float m_adaptiveStrength = 1.0f;
  int m_adaptiveMode = 1;

  bool m_hasColor = false;
  std::array<float,9> m_colorM = {1,0,0, 0,1,0, 0,0,1};
  std::array<float,3> m_colorOffset = {0,0,0};

  // Controls
  float m_blendGamma = 1.0f;
  BlendMode m_blendMode = BlendMode::Simple;
  float m_mbLowLod = 1.5f;
  float m_mbHighSharpness = 2.0f;
  float m_poissonMix = 0.0f;
  bool m_useMipmap = false;
  float m_brightness = 1.0f;
  float m_blackLift = 0.0f;
  bool m_enabled = true;
};

} // namespace runtime_player
