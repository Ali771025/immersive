#include "MultiPreviewWidget.hpp"
#include <QPainter>
#include <QDebug>
#include <QVector3D>
#include <QMatrix3x3>
#include <QFile>
#include <stdexcept>
#include <algorithm>
#include <unordered_map>

#include <cir/Mesh.hpp>
#include <cir/MeshIO.hpp>

namespace runtime_player {

// Borrowed helpers from WarpView for consistency.
static GLuint CreateTextureRGBA8(int w, int h, const void* data, bool mipmap) {
  GLuint tex=0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, w, h, 0, GL_RGBA, GL_UNSIGNED_BYTE, data);
  glBindTexture(GL_TEXTURE_2D, 0);
  return tex;
}

static void UpdateTextureRGBA8(GLuint tex, int w, int h, const void* data, bool mipmap) {
  (void)mipmap;
  glBindTexture(GL_TEXTURE_2D, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_BYTE, data);
  glBindTexture(GL_TEXTURE_2D, 0);
}

static GLuint CreateTextureRGBA16(int w, int h, const void* data, bool mipmap) {
  GLuint tex=0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA16, w, h, 0, GL_RGBA, GL_UNSIGNED_SHORT, data);
  glBindTexture(GL_TEXTURE_2D, 0);
  return tex;
}

static void UpdateTextureRGBA16(GLuint tex, int w, int h, const void* data, bool mipmap) {
  (void)mipmap;
  glBindTexture(GL_TEXTURE_2D, tex);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  glTexSubImage2D(GL_TEXTURE_2D, 0, 0, 0, w, h, GL_RGBA, GL_UNSIGNED_SHORT, data);
  glBindTexture(GL_TEXTURE_2D, 0);
}

static GLuint CreateTextureR8FromImage(const QImage& in, bool mipmap) {
  QImage g = in.convertToFormat(QImage::Format_Grayscale8);
  GLuint tex=0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, g.bytesPerLine());
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, g.width(), g.height(), 0, GL_RED, GL_UNSIGNED_BYTE, g.constBits());
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
  return tex;
}

static GLuint CreateTextureR16FromImage(const QImage& in) {
  QImage g = in.convertToFormat(QImage::Format_Grayscale16);
  GLuint tex=0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  glPixelStorei(GL_UNPACK_ROW_LENGTH, g.bytesPerLine() / 2);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, g.width(), g.height(), 0, GL_RED, GL_UNSIGNED_SHORT, g.constBits());
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
  return tex;
}

static int toAdaptiveMode(const std::string& m) {
  if (m == "edges") return 2;
  if (m == "contrast") return 3;
  return 1;
}

MultiPreviewWidget::MultiPreviewWidget(QWidget* parent)
  : QOpenGLWidget(parent) {
  setMinimumSize(440, 248);
  startTimer(16);
}

MultiPreviewWidget::~MultiPreviewWidget() {
  makeCurrent();
  destroyChannels();
  if (m_testPatternTex) { glDeleteTextures(1, &m_testPatternTex); m_testPatternTex = 0; }
  doneCurrent();
}

void MultiPreviewWidget::setProjectData(const std::filesystem::path& projectDir,
                                        const std::vector<cir::Channel>& channels,
                                        const std::vector<bool>& runtimeEnabled,
                                        std::optional<float> horizontalOverlap) {
  m_projectDir = projectDir;
  m_channels = channels;
  m_horizontalOverlap = horizontalOverlap;
  m_runtimeEnabled = runtimeEnabled;
  if (m_runtimeEnabled.size() != m_channels.size()) {
    m_runtimeEnabled.assign(m_channels.size(), true);
  }
  if (m_videos.size() != m_channels.size()) {
    m_videos.resize(m_channels.size());
  }
  m_useMipmap = anyMultiBand();
  if (m_glReady) {
    try {
      makeCurrent();
      if (m_testPatternTex) { glDeleteTextures(1, &m_testPatternTex); m_testPatternTex = 0; }
      rebuildChannels(true);
      ensureTestPatternTexture();
      doneCurrent();
    } catch (const std::exception& e) {
      qWarning() << "MultiPreview setProjectData failed:" << e.what();
      doneCurrent();
    }
  }
  update();
}

void MultiPreviewWidget::updateChannels(const std::vector<cir::Channel>& channels,
                                        const std::vector<bool>& runtimeEnabled) {
  m_channels = channels;
  m_runtimeEnabled = runtimeEnabled;
  if (m_runtimeEnabled.size() != m_channels.size()) {
    m_runtimeEnabled.assign(m_channels.size(), true);
  }
  if (m_videos.size() != m_channels.size()) {
    m_videos.resize(m_channels.size());
  }
  const bool wantMipmap = anyMultiBand();
  if (wantMipmap != m_useMipmap) {
    m_useMipmap = wantMipmap;
    if (m_glReady) {
      try {
        makeCurrent();
        if (m_testPatternTex) { glDeleteTextures(1, &m_testPatternTex); m_testPatternTex = 0; }
        rebuildChannels(true);
        ensureTestPatternTexture();
        doneCurrent();
      } catch (const std::exception& e) {
        qWarning() << "MultiPreview updateChannels failed (mipmap switch):" << e.what();
        doneCurrent();
      }
    }
    update();
    return;
  }

  if (m_glReady) {
    try {
      makeCurrent();
      rebuildChannels(false);
      doneCurrent();
    } catch (const std::exception& e) {
      qWarning() << "MultiPreview updateChannels failed:" << e.what();
      doneCurrent();
    }
  }
  update();
}

void MultiPreviewWidget::setVideoSources(const std::vector<std::shared_ptr<cir::video::GstVideoSource>>& srcs) {
  m_videos = srcs;
  if (m_videos.size() < m_channels.size()) {
    m_videos.resize(m_channels.size());
  }
  update();
}

void MultiPreviewWidget::setTestPatternEnabled(bool enabled) {
  m_useTestPattern = enabled;
  if (m_glReady && enabled) {
    try {
      makeCurrent();
      if (m_testPatternTex) { glDeleteTextures(1, &m_testPatternTex); m_testPatternTex = 0; }
      ensureTestPatternTexture();
      doneCurrent();
    } catch (const std::exception& e) {
      qWarning() << "MultiPreview setTestPatternEnabled failed:" << e.what();
      doneCurrent();
    }
  }
  update();
}

void MultiPreviewWidget::setGlobalBrightness(float b) {
  m_globalBrightness = std::max(0.0f, b);
  update();
}

void MultiPreviewWidget::setOverlayMode(OverlayMode mode) {
  m_overlayMode = mode;
  update();
}

void MultiPreviewWidget::setSeparateOutputs(bool separate) {
  m_separateOutputs = separate;
  update();
}

void MultiPreviewWidget::initializeGL() {
  try {
    initializeOpenGLFunctions();
    m_glReady = true;
    const GLubyte* glVer = glGetString(GL_VERSION);
    const GLubyte* glVendor = glGetString(GL_VENDOR);
    const GLubyte* glRenderer = glGetString(GL_RENDERER);
    qInfo() << "MultiPreview GL:"
            << (glVer ? reinterpret_cast<const char*>(glVer) : "unknown")
            << "|"
            << (glVendor ? reinterpret_cast<const char*>(glVendor) : "unknown")
            << "|"
            << (glRenderer ? reinterpret_cast<const char*>(glRenderer) : "unknown");

    glDisable(GL_DEPTH_TEST);
    glDisable(GL_CULL_FACE);

    ensureProgram();
    if (!m_prog.isLinked()) {
      qWarning() << "MultiPreview GL program is not ready.";
      return;
    }
    ensureTestPatternTexture();
    rebuildChannels(true);
  } catch (const std::exception& e) {
    qWarning() << "MultiPreview initializeGL failed:" << e.what();
    m_glReady = false;
  }
}

void MultiPreviewWidget::resizeGL(int w, int h) {
  glViewport(0, 0, w, h);
}

void MultiPreviewWidget::timerEvent(QTimerEvent*) {
  if (!isVisible() || m_useTestPattern) return;
  for (size_t i = 0; i < m_states.size() && i < m_videos.size(); ++i) {
    const auto& src = m_videos[i];
    const auto& state = m_states[i];
    if (!state.enabled || !state.vao.isCreated() || !src || !src->IsRunning()) continue;
    const auto frame = src->LatestFrame();
    if (frame && state.uploadedFrame.lock() != frame) {
      update();
      return;
    }
  }
}

void MultiPreviewWidget::ensureProgram() {
  if (m_prog.isLinked()) return;

  QFile vsFile(":/shaders/warp.vert.glsl");
  QFile fsFile(":/shaders/warp.frag.glsl");
  if (!vsFile.open(QIODevice::ReadOnly) || !fsFile.open(QIODevice::ReadOnly)) {
    qWarning() << "MultiPreview: failed to open shader resources";
    return;
  }
  const QByteArray vsSrc = vsFile.readAll();
  const QByteArray fsSrc = fsFile.readAll();

  if (!m_prog.addShaderFromSourceCode(QOpenGLShader::Vertex, vsSrc)) {
    qWarning() << "MultiPreview vertex shader error:" << m_prog.log();
    return;
  }
  if (!m_prog.addShaderFromSourceCode(QOpenGLShader::Fragment, fsSrc)) {
    qWarning() << "MultiPreview fragment shader error:" << m_prog.log();
    return;
  }
  if (!m_prog.link()) {
    qWarning() << "MultiPreview shader link error:" << m_prog.log();
    return;
  }
}

void MultiPreviewWidget::destroyChannels() {
  for (auto& st : m_states) {
    if (st.inputTex) { glDeleteTextures(1, &st.inputTex); st.inputTex = 0; }
    if (st.blendTex) { glDeleteTextures(1, &st.blendTex); st.blendTex = 0; }
    if (st.blackTex) { glDeleteTextures(1, &st.blackTex); st.blackTex = 0; }
    if (st.gainTex) { glDeleteTextures(1, &st.gainTex); st.gainTex = 0; }
    if (st.adaptiveTex) { glDeleteTextures(1, &st.adaptiveTex); st.adaptiveTex = 0; }
    st.ibo.destroy();
    st.vbo.destroy();
    st.vao.destroy();
  }
  m_states.clear();
}

void MultiPreviewWidget::rebuildChannels(bool reloadTextures) {
  if (!m_glReady) return;
  if (m_projectDir.empty()) {
    destroyChannels();
    return;
  }

  const bool resizeChanged = (m_states.size() != m_channels.size());
  if (reloadTextures || resizeChanged) {
    destroyChannels();
  }

  if (m_states.size() != m_channels.size()) {
    m_states.resize(m_channels.size());
  }

  for (size_t i=0; i<m_channels.size(); ++i) {
    const auto& ch = m_channels[i];
    auto& st = m_states[i];

    st.enabled = (i < m_runtimeEnabled.size()) ? m_runtimeEnabled[i] : true;

    const std::filesystem::path meshPath = m_projectDir / ch.mesh.path;
    const std::filesystem::path blendPath = ch.blend.path.empty() ? std::filesystem::path{} : m_projectDir / ch.blend.path;
    const std::filesystem::path blackPath = ch.black.mask_path.empty() ? std::filesystem::path{} : m_projectDir / ch.black.mask_path;
    const std::filesystem::path gainPath = (!ch.photo.enabled || ch.photo.gain_path.empty()) ? std::filesystem::path{} : m_projectDir / ch.photo.gain_path;
    const std::filesystem::path adaptivePath = (!ch.blend.adaptive.enabled || ch.blend.adaptive.map_path.empty())
                                               ? std::filesystem::path{}
                                               : m_projectDir / ch.blend.adaptive.map_path;

    const bool needReload = reloadTextures ||
                            resizeChanged ||
                            st.meshPath != meshPath ||
                            st.blendPath != blendPath ||
                            st.blackPath != blackPath ||
                            st.gainPath != gainPath ||
                            st.adaptivePath != adaptivePath;

    if (needReload) {
      if (st.blendTex) { glDeleteTextures(1, &st.blendTex); st.blendTex = 0; }
      if (st.blackTex) { glDeleteTextures(1, &st.blackTex); st.blackTex = 0; }
      if (st.gainTex) { glDeleteTextures(1, &st.gainTex); st.gainTex = 0; }
      if (st.adaptiveTex) { glDeleteTextures(1, &st.adaptiveTex); st.adaptiveTex = 0; }
      st.ibo.destroy();
      st.vbo.destroy();
      st.vao.destroy();

      st.meshPath = meshPath;
      st.blendPath = blendPath;
      st.blackPath = blackPath;
      st.gainPath = gainPath;
      st.adaptivePath = adaptivePath;

      // Mesh load
      if (std::filesystem::exists(meshPath)) {
        try {
          st.mesh = cir::MeshIO::Load(meshPath);
        } catch (...) {
          st.mesh = {};
        }
      } else {
        st.mesh = {};
      }
      st.indices.clear();

      if (st.mesh.Valid()) {
        st.indices = cir::BuildGridIndices(st.mesh.grid_w, st.mesh.grid_h);
        if (!st.vao.isCreated()) st.vao.create();
        if (!st.vbo.isCreated()) st.vbo.create();
        if (!st.ibo.isCreated()) st.ibo.create();

        QOpenGLVertexArrayObject::Binder binder(&st.vao);
        st.vbo.bind();
        st.vbo.allocate(st.mesh.vertices.data(), (int)(st.mesh.vertices.size() * sizeof(cir::MeshVertex)));

        st.ibo.bind();
        st.ibo.allocate(st.indices.data(), (int)(st.indices.size() * sizeof(uint32_t)));

        m_prog.bind();
        m_prog.enableAttributeArray(0);
        m_prog.enableAttributeArray(1);
        m_prog.setAttributeBuffer(0, GL_FLOAT, offsetof(cir::MeshVertex, pos_x), 2, sizeof(cir::MeshVertex));
        m_prog.setAttributeBuffer(1, GL_FLOAT, offsetof(cir::MeshVertex, u), 2, sizeof(cir::MeshVertex));
        m_prog.release();

        st.vbo.release();
        st.ibo.release();
      }

      // Blend mask
      st.hasBlend = false;
      if (!blendPath.empty() && std::filesystem::exists(blendPath)) {
        QImage mask(QString::fromStdString(blendPath.string()));
        if (!mask.isNull()) {
          st.blendTex = CreateTextureR8FromImage(mask, m_useMipmap);
          st.hasBlend = true;
          if (m_useMipmap) {
            glBindTexture(GL_TEXTURE_2D, st.blendTex);
            glGenerateMipmap(GL_TEXTURE_2D);
            glBindTexture(GL_TEXTURE_2D, 0);
          }
        }
      }

      // Black mask
      st.hasBlack = false;
      if (!blackPath.empty() && std::filesystem::exists(blackPath)) {
        QImage mask(QString::fromStdString(blackPath.string()));
        if (!mask.isNull()) {
          st.blackTex = CreateTextureR8FromImage(mask, false);
          st.hasBlack = true;
        }
      }

      // Gain map
      st.hasGain = false;
      if (!gainPath.empty() && std::filesystem::exists(gainPath)) {
        QImage gain(QString::fromStdString(gainPath.string()));
        if (!gain.isNull()) {
          st.hasGain = true;
          if (gain.format() == QImage::Format_Grayscale16) {
            st.gainTex = CreateTextureR16FromImage(gain);
          } else {
            QImage g16 = gain.convertToFormat(QImage::Format_Grayscale16);
            if (!g16.isNull()) st.gainTex = CreateTextureR16FromImage(g16);
            else st.gainTex = CreateTextureR8FromImage(gain, false);
          }
        }
      }

      // Content-adaptive map
      st.hasAdaptive = false;
      if (!adaptivePath.empty() && std::filesystem::exists(adaptivePath)) {
        QImage map(QString::fromStdString(adaptivePath.string()));
        if (!map.isNull()) {
          st.adaptiveTex = CreateTextureR8FromImage(map, false);
          st.hasAdaptive = true;
        }
      }
    }

    // Runtime params (always refresh)
    st.blendGamma = ch.blend.gamma;
    st.blendMode = (ch.blend.mode == "multiband") ? 1 : (ch.blend.mode == "poisson" ? 2 : 0);
    st.mbLowLod = ch.blend.mb_low_lod;
    st.mbHighSharpness = ch.blend.mb_high_sharpness;
    st.poissonMix = ch.blend.poisson_mix;
    st.blackLift = ch.black.lift;

    st.gainMin = ch.photo.gain_min;
    st.gainMax = ch.photo.gain_max;
    st.hasGain = (st.gainTex != 0) && ch.photo.enabled;

    st.hasColor = ch.color.enabled;
    st.colorM = ch.color.M;
    st.colorOffset = ch.color.offset;
    st.adaptiveStrength = ch.blend.adaptive.strength;
    st.adaptiveMode = toAdaptiveMode(ch.blend.adaptive.mode);
    st.hasAdaptive = (st.adaptiveTex != 0) && ch.blend.adaptive.enabled;
  }
}

void MultiPreviewWidget::ensureTestPatternTexture() {
  if (m_testPatternTex) return;
  const QImage img = makeTestPatternImage(1024, 1024).convertToFormat(QImage::Format_RGBA8888);
  m_testPatternTex = CreateTextureRGBA8(img.width(), img.height(), img.constBits(), m_useMipmap);
  if (m_useMipmap) {
    glBindTexture(GL_TEXTURE_2D, m_testPatternTex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
}

GLuint MultiPreviewWidget::uploadVideoFrameIfNeeded(ChannelState& st, int channelIdx) {
  if (channelIdx < 0 || channelIdx >= (int)m_videos.size()) return 0;
  const auto& src = m_videos[(size_t)channelIdx];
  if (!src || !src->IsRunning()) return 0;
  auto frame = src->LatestFrame();
  if (!frame) return 0;
  if (st.inputTex && st.uploadedFrame.lock() == frame) return st.inputTex;

  const int w = frame->width;
  const int h = frame->height;
  const bool isHdr = (frame->format == cir::video::VideoPixelFormat::RGBA16 && !frame->rgba16.empty());
  const void* data = isHdr ? static_cast<const void*>(frame->rgba16.data())
                           : static_cast<const void*>(frame->rgba.data());
  if (!data) return 0;

  if (!st.inputTex || st.inputW != w || st.inputH != h || st.inputIsHdr != isHdr) {
    if (st.inputTex) { glDeleteTextures(1, &st.inputTex); st.inputTex = 0; }
    st.inputW = w;
    st.inputH = h;
    st.inputIsHdr = isHdr;
    if (isHdr) {
      st.inputTex = CreateTextureRGBA16(w, h, data, m_useMipmap);
    } else {
      st.inputTex = CreateTextureRGBA8(w, h, data, m_useMipmap);
    }
  } else {
    if (isHdr) {
      UpdateTextureRGBA16(st.inputTex, w, h, data, m_useMipmap);
    } else {
      UpdateTextureRGBA8(st.inputTex, w, h, data, m_useMipmap);
    }
  }
  if (m_useMipmap) {
    glBindTexture(GL_TEXTURE_2D, st.inputTex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  st.uploadedFrame = frame;
  return st.inputTex;
}

QImage MultiPreviewWidget::makeTestPatternImage(int w, int h) const {
  QImage img(w, h, QImage::Format_RGBA8888);
  img.fill(QColor(24, 24, 28));
  QPainter p(&img);
  p.setRenderHint(QPainter::Antialiasing, false);

  const int cell = 64;
  for (int y = 0; y < h; y += cell) {
    for (int x = 0; x < w; x += cell) {
      bool on = ((x / cell) + (y / cell)) % 2 == 0;
      p.fillRect(x, y, cell, cell, on ? QColor(80,80,90) : QColor(145,145,160));
    }
  }

  p.setPen(QPen(QColor(180, 120, 255, 200), 3));
  for (int x = 0; x <= w; x += 128) p.drawLine(x, 0, x, h);
  for (int y = 0; y <= h; y += 128) p.drawLine(0, y, w, y);

  p.setPen(QPen(QColor(255, 80, 80, 220), 5));
  p.drawLine(w/2, 0, w/2, h);
  p.drawLine(0, h/2, w, h/2);

  p.setPen(QPen(QColor(255,255,0,220), 4));
  p.drawRect(10, 10, 150, 150);
  p.drawRect(w-160, 10, 150, 150);
  p.drawRect(10, h-160, 150, 150);
  p.drawRect(w-160, h-160, 150, 150);

  p.setPen(QPen(Qt::white, 3));
  p.drawText(20, 44, "calibration_ir - MULTI PREVIEW FALLBACK");
  p.end();
  return img;
}

bool MultiPreviewWidget::anyMultiBand() const {
  for (const auto& ch : m_channels) {
    if (ch.blend.mode == "multiband") return true;
  }
  return false;
}

QColor MultiPreviewWidget::tintForIndex(int idx) const {
  static const QColor palette[] = {
    QColor(0, 220, 220),
    QColor(255, 120, 180),
    QColor(180, 200, 80),
    QColor(200, 120, 255),
    QColor(120, 220, 140)
  };
  if (idx < 0) return QColor(255,255,255);
  return palette[idx % (int)(sizeof(palette)/sizeof(palette[0]))];
}

void MultiPreviewWidget::paintGL() {
  if (!m_glReady || !m_prog.isLinked()) return;

  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);

  if (m_states.empty()) return;
  const bool horizontalLayout = m_states.size() > 1 && (m_separateOutputs || m_horizontalOverlap.has_value());
  float spacing = 0.0f;
  if (horizontalLayout) spacing = m_separateOutputs ? 1.0f : 1.0f - *m_horizontalOverlap;
  const float canvasWidth = 1.0f + (m_states.size() - 1) * spacing;
  const float scaleX = 1.0f / canvasWidth;
  const bool showBlend = !m_separateOutputs || m_overlayMode == OverlayMode::Blend;

  const int framebufferWidth = qRound(width() * devicePixelRatioF());
  const int framebufferHeight = qRound(height() * devicePixelRatioF());
  int viewWidth = framebufferWidth;
  int viewHeight = framebufferHeight;
  if (horizontalLayout) {
    const auto& output = m_channels.front().output;
    const double aspect = static_cast<double>(std::max(1, output.width)) * canvasWidth /
                          std::max(1, output.height);
    viewWidth = std::min(viewWidth, qRound(viewHeight * aspect));
    viewHeight = std::min(viewHeight, qRound(viewWidth / aspect));
  }
  glViewport((framebufferWidth - viewWidth) / 2, (framebufferHeight - viewHeight) / 2,
             viewWidth, viewHeight);
  if (m_useTestPattern) {
    ensureTestPatternTexture();
  }

  glEnable(GL_BLEND);
  glBlendFuncSeparate(GL_ONE, GL_ONE, GL_ZERO, GL_ONE);

  m_prog.bind();
  m_prog.setUniformValue("u_viewScaleX", scaleX);
  std::unordered_map<const cir::video::GstVideoSource*, GLuint> inputs;

  for (int i=0; i<(int)m_states.size(); ++i) {
    auto& st = m_states[(size_t)i];
    if (!st.mesh.Valid() || st.indices.empty() || !st.vao.isCreated()) continue;
    if (!st.enabled) continue;

    GLuint inputTex = 0;
    if (m_useTestPattern) {
      inputTex = m_testPatternTex;
    } else if (static_cast<size_t>(i) < m_videos.size() && m_videos[i]) {
      // The overlapping views must sample the same frame when they share one source.
      auto [input, added] = inputs.try_emplace(m_videos[i].get(), 0);
      if (added) input->second = uploadVideoFrameIfNeeded(st, i);
      inputTex = input->second;
    }
    if (!inputTex) continue;

    QOpenGLVertexArrayObject::Binder binder(&st.vao);
    m_prog.setUniformValue("u_viewOffsetX", scaleX * (1.0f + 2.0f * i * spacing) - 1.0f);

    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, inputTex);
    m_prog.setUniformValue("u_input", 0);

    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, st.hasBlend ? st.blendTex : inputTex);
    m_prog.setUniformValue("u_blend", 1);

    glActiveTexture(GL_TEXTURE2);
    glBindTexture(GL_TEXTURE_2D, st.hasBlack ? st.blackTex : inputTex);
    m_prog.setUniformValue("u_blackMask", 2);

    glActiveTexture(GL_TEXTURE3);
    glBindTexture(GL_TEXTURE_2D, st.hasGain ? st.gainTex : inputTex);
    m_prog.setUniformValue("u_gain", 3);

    glActiveTexture(GL_TEXTURE4);
    glBindTexture(GL_TEXTURE_2D, st.hasAdaptive ? st.adaptiveTex : inputTex);
    m_prog.setUniformValue("u_adaptive", 4);

    m_prog.setUniformValue("u_blendGamma", st.blendGamma);
    m_prog.setUniformValue("u_blendMode", st.blendMode);
    m_prog.setUniformValue("u_mbLowLod", st.mbLowLod);
    m_prog.setUniformValue("u_mbHighSharpness", st.mbHighSharpness);
    m_prog.setUniformValue("u_poissonMix", st.poissonMix);
    m_prog.setUniformValue("u_brightness", m_globalBrightness);
    m_prog.setUniformValue("u_blackLift", st.blackLift);
    m_prog.setUniformValue("u_channelEnabled", 1);
    m_prog.setUniformValue("u_hasBlackMask", st.hasBlack ? 1 : 0);
    m_prog.setUniformValue("u_hasBlendMask", showBlend && st.hasBlend ? 1 : 0);
    m_prog.setUniformValue("u_hasGainMap", st.hasGain ? 1 : 0);
    m_prog.setUniformValue("u_hasAdaptive", showBlend && st.hasAdaptive ? 1 : 0);
    m_prog.setUniformValue("u_gainMin", st.gainMin);
    m_prog.setUniformValue("u_gainMax", st.gainMax);
    m_prog.setUniformValue("u_adaptiveStrength", st.adaptiveStrength);
    m_prog.setUniformValue("u_adaptiveMode", st.adaptiveMode);

    QMatrix3x3 CM;
    CM(0,0)=st.colorM[0]; CM(0,1)=st.colorM[1]; CM(0,2)=st.colorM[2];
    CM(1,0)=st.colorM[3]; CM(1,1)=st.colorM[4]; CM(1,2)=st.colorM[5];
    CM(2,0)=st.colorM[6]; CM(2,1)=st.colorM[7]; CM(2,2)=st.colorM[8];
    m_prog.setUniformValue("u_colorM", CM);
    m_prog.setUniformValue("u_colorOffset", QVector3D(st.colorOffset[0], st.colorOffset[1], st.colorOffset[2]));
    m_prog.setUniformValue("u_hasColor", st.hasColor ? 1 : 0);

    QColor tint = tintForIndex(i);
    m_prog.setUniformValue("u_overlayMode", (int)m_overlayMode);
    m_prog.setUniformValue("u_overlayTint", QVector3D(tint.redF(), tint.greenF(), tint.blueF()));
    m_prog.setUniformValue("u_overlayMix", m_overlayMode == OverlayMode::None ? 0.0f : 0.65f);

    // Some drivers require explicit element-buffer bind right before indexed draw.
    if (!st.ibo.isCreated()) continue;
    st.ibo.bind();
    glDrawElements(GL_TRIANGLES, (GLsizei)st.indices.size(), GL_UNSIGNED_INT, nullptr);
    st.ibo.release();
  }

  m_prog.release();
  glDisable(GL_BLEND);
}

} // namespace runtime_player
