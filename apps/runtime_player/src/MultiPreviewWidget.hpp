#pragma once
#include <QOpenGLWidget>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLFunctions>
#include <QImage>
#include <array>
#include <deque>
#include <vector>
#include <memory>
#include <filesystem>

#include <cir/Types.hpp>
#include <cir/Mesh.hpp>
#include <cir/video/GstVideoSource.hpp>

namespace runtime_player {

// Composite preview for multiple projectors/channels on a single canvas.
class MultiPreviewWidget : public QOpenGLWidget, protected QOpenGLFunctions {
  Q_OBJECT
public:
  enum class OverlayMode { None=0, Blend=1, Black=2, Gain=3, Color=4 };

  explicit MultiPreviewWidget(QWidget* parent = nullptr);
  ~MultiPreviewWidget() override;

  void setProjectData(const std::filesystem::path& projectDir,
                      const std::vector<cir::Channel>& channels,
                      const std::vector<bool>& runtimeEnabled,
                      std::optional<float> horizontalOverlap = std::nullopt);
  // Lightweight refresh when only blend/gain/color params change.
  void updateChannels(const std::vector<cir::Channel>& channels,
                      const std::vector<bool>& runtimeEnabled);

  void setVideoSources(const std::vector<std::shared_ptr<cir::video::GstVideoSource>>& srcs);
  void setTestPatternEnabled(bool enabled);
  void setGlobalBrightness(float b);
  void setOverlayMode(OverlayMode mode);
  void setSeparateOutputs(bool separate);

protected:
  void initializeGL() override;
  void resizeGL(int w, int h) override;
  void paintGL() override;
  void timerEvent(QTimerEvent* ev) override;

private:
  struct ChannelState {
    cir::Mesh mesh{};
    std::filesystem::path meshPath;
    std::filesystem::path blendPath;
    std::filesystem::path blackPath;
    std::filesystem::path gainPath;
    std::filesystem::path adaptivePath;
    std::vector<uint32_t> indices;
    QOpenGLVertexArrayObject vao;
    QOpenGLBuffer vbo{QOpenGLBuffer::VertexBuffer};
    QOpenGLBuffer ibo{QOpenGLBuffer::IndexBuffer};

    // Per-channel live input texture.
    GLuint inputTex = 0;
    int inputW = 0;
    int inputH = 0;
    bool inputIsHdr = false;
    std::weak_ptr<const cir::video::VideoFrame> uploadedFrame;

    GLuint blendTex = 0;
    GLuint blackTex = 0;
    GLuint gainTex = 0;
    GLuint adaptiveTex = 0;
    bool hasBlend = false;
    bool hasBlack = false;
    bool hasGain = false;
    bool hasAdaptive = false;

    float blendGamma = 1.0f;
    int blendMode = 0;
    float mbLowLod = 1.5f;
    float mbHighSharpness = 2.0f;
    float poissonMix = 0.0f;
    float blackLift = 0.0f;

    float gainMin = 0.6f;
    float gainMax = 1.4f;
    float adaptiveStrength = 1.0f;
    int adaptiveMode = 1;

    bool hasColor = false;
    std::array<float,9> colorM = {1,0,0, 0,1,0, 0,0,1};
    std::array<float,3> colorOffset = {0,0,0};

    bool enabled = true;
  };

  void ensureProgram();
  void rebuildChannels(bool reloadTextures);
  void destroyChannels();

  void ensureTestPatternTexture();
  GLuint uploadVideoFrameIfNeeded(ChannelState& st, int channelIdx);
  QImage makeTestPatternImage(int w, int h) const;

  bool anyMultiBand() const;
  QColor tintForIndex(int idx) const;

  bool m_glReady = false;
  QOpenGLShaderProgram m_prog;

  // Shared test-pattern fallback (used when no channel video is running).
  GLuint m_testPatternTex = 0;
  bool m_useTestPattern = true;
  bool m_useMipmap = false;
  std::vector<std::shared_ptr<cir::video::GstVideoSource>> m_videos;

  std::filesystem::path m_projectDir;
  std::vector<cir::Channel> m_channels;
  std::optional<float> m_horizontalOverlap;
  bool m_separateOutputs = false;
  std::vector<bool> m_runtimeEnabled;
  std::deque<ChannelState> m_states;

  float m_globalBrightness = 1.0f;
  OverlayMode m_overlayMode = OverlayMode::None;
};

} // namespace runtime_player
