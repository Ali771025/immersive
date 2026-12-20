#include "WarpView.hpp"
#include <QFile>
#include <QPainter>
#include <QDebug>
#include <QVector3D>
#include <QMatrix3x3>
#include <stdexcept>

namespace runtime_player {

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
  // Convert image to Grayscale8
  QImage g = in.convertToFormat(QImage::Format_Grayscale8);
  GLuint tex=0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, mipmap ? GL_LINEAR_MIPMAP_LINEAR : GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 1);
  // In ES 3.0+ GL_R8 is available.
  glPixelStorei(GL_UNPACK_ROW_LENGTH, g.bytesPerLine());
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R8, g.width(), g.height(), 0, GL_RED, GL_UNSIGNED_BYTE, g.constBits());
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
  return tex;
}

static GLuint CreateTextureR16FromImage(const QImage& in) {
  // Convert image to Grayscale16
  QImage g = in.convertToFormat(QImage::Format_Grayscale16);
  GLuint tex=0;
  glGenTextures(1, &tex);
  glBindTexture(GL_TEXTURE_2D, tex);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
  glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
  glPixelStorei(GL_UNPACK_ALIGNMENT, 2);
  // GL_R16 is available in ES 3.0+. If your platform lacks normalized 16-bit textures,
  // fall back to 8-bit.
  glPixelStorei(GL_UNPACK_ROW_LENGTH, g.bytesPerLine() / 2);
  glTexImage2D(GL_TEXTURE_2D, 0, GL_R16, g.width(), g.height(), 0, GL_RED, GL_UNSIGNED_SHORT, g.constBits());
  glPixelStorei(GL_UNPACK_ROW_LENGTH, 0);
  glBindTexture(GL_TEXTURE_2D, 0);
  return tex;
}

WarpView::WarpView(QWidget* parent)
  : QOpenGLWidget(parent),
    m_vbo(QOpenGLBuffer::VertexBuffer),
    m_ibo(QOpenGLBuffer::IndexBuffer) {
  setMinimumSize(440, 248);
  // Poll the live input for new frames.
  startTimer(16); // ~60fps
}

WarpView::~WarpView() {
  makeCurrent();
  if (m_adaptiveTex) { glDeleteTextures(1, &m_adaptiveTex); m_adaptiveTex = 0; }
  if (m_blackTex) { glDeleteTextures(1, &m_blackTex); m_blackTex = 0; }
  if (m_gainTex) { glDeleteTextures(1, &m_gainTex); m_gainTex = 0; }
  if (m_blendTex) { glDeleteTextures(1, &m_blendTex); m_blendTex = 0; }
  if (m_inputTex) { glDeleteTextures(1, &m_inputTex); m_inputTex = 0; }
  m_ibo.destroy();
  m_vbo.destroy();
  m_vao.destroy();
  m_prog.removeAllShaders();
  doneCurrent();
}

void WarpView::setVideoSource(std::shared_ptr<cir::video::GstVideoSource> src) {
  m_video = std::move(src);
  update();
}

void WarpView::setForcePatternFallback(bool enabled) {
  m_forcePatternFallback = enabled;
  update();
}

void WarpView::setTestPatternEnabled(bool enabled) {
  m_useTestPattern = enabled;
  update();
}

void WarpView::setBlendMask(const QImage& mask) {
  m_blendImg = mask;
  m_hasBlendMask = !m_blendImg.isNull();
  if (m_glReady) {
    makeCurrent();
    if (m_blendTex) { glDeleteTextures(1, &m_blendTex); m_blendTex = 0; }
    ensureBlendTexture();
    doneCurrent();
    update();
  }
}

void WarpView::setBlendMode(BlendMode mode, float mbLowLod, float mbHighSharpness, float poissonMix) {
  m_blendMode = mode;
  m_mbLowLod = mbLowLod;
  m_mbHighSharpness = mbHighSharpness;
  m_poissonMix = poissonMix;
  const bool wantMipmap = (mode == BlendMode::MultiBand);
  if (wantMipmap != m_useMipmap) {
    m_useMipmap = wantMipmap;
    if (m_glReady) {
      makeCurrent();
      if (m_inputTex) { glDeleteTextures(1, &m_inputTex); m_inputTex = 0; }
      if (m_blendTex) { glDeleteTextures(1, &m_blendTex); m_blendTex = 0; }
      doneCurrent();
    }
  }
  update();
}

void WarpView::clearBlendMask() {
  m_hasBlendMask = false;
  if (m_glReady) {
    makeCurrent();
    if (m_blendTex) { glDeleteTextures(1, &m_blendTex); m_blendTex = 0; }
    doneCurrent();
    update();
  }
}

void WarpView::setBlackMask(const QImage& mask) {
  m_blackImg = mask;
  m_hasBlackMask = !m_blackImg.isNull();
  if (m_glReady) {
    makeCurrent();
    if (m_blackTex) { glDeleteTextures(1, &m_blackTex); m_blackTex = 0; }
  if (m_gainTex) { glDeleteTextures(1, &m_gainTex); m_gainTex = 0; }
    ensureBlackTexture();
    doneCurrent();
    update();
  }
}

void WarpView::clearBlackMask() {
  m_hasBlackMask = false;
  if (m_glReady) {
    makeCurrent();
    if (m_blackTex) { glDeleteTextures(1, &m_blackTex); m_blackTex = 0; }
  if (m_gainTex) { glDeleteTextures(1, &m_gainTex); m_gainTex = 0; }
    doneCurrent();
    update();
  }
}

void WarpView::setGainMap(const QImage& gainMask, float gainMin, float gainMax, bool enabled) {
  m_gainImg = gainMask;
  m_gainMin = gainMin;
  m_gainMax = gainMax;
  m_hasGainMap = enabled && !m_gainImg.isNull();
  if (m_glReady) {
    makeCurrent();
    if (m_gainTex) { glDeleteTextures(1, &m_gainTex); m_gainTex = 0; }
    ensureGainTexture();
    doneCurrent();
    update();
  }
}

void WarpView::clearGainMap() {
  m_hasGainMap = false;
  if (m_glReady) {
    makeCurrent();
    if (m_gainTex) { glDeleteTextures(1, &m_gainTex); m_gainTex = 0; }
    doneCurrent();
    update();
  }
}

void WarpView::setContentAdaptiveMap(const QImage& map, float strength, int mode) {
  m_adaptiveImg = map;
  m_adaptiveStrength = strength;
  m_adaptiveMode = mode;
  m_hasAdaptive = !m_adaptiveImg.isNull();
  if (m_glReady) {
    makeCurrent();
    if (m_adaptiveTex) { glDeleteTextures(1, &m_adaptiveTex); m_adaptiveTex = 0; }
    ensureAdaptiveTexture();
    doneCurrent();
    update();
  }
}

void WarpView::clearContentAdaptiveMap() {
  m_hasAdaptive = false;
  if (m_glReady) {
    makeCurrent();
    if (m_adaptiveTex) { glDeleteTextures(1, &m_adaptiveTex); m_adaptiveTex = 0; }
    doneCurrent();
    update();
  }
}

void WarpView::setColorCorrection(const std::array<float,9>& M, const std::array<float,3>& offset, bool enabled) {
  m_colorM = M;
  m_colorOffset = offset;
  m_hasColor = enabled;
  if (m_glReady) update();
}

void WarpView::clearColorCorrection() {
  m_hasColor = false;
  if (m_glReady) update();
}

void WarpView::setBlendGamma(float g) {
  m_blendGamma = std::max(0.01f, g);
  update();
}

void WarpView::setBrightness(float b) {
  m_brightness = std::max(0.0f, b);
  update();
}

void WarpView::setBlackLift(float lift) {
  m_blackLift = std::max(0.0f, lift);
  update();
}

void WarpView::setChannelEnabled(bool en) {
  m_enabled = en;
  update();
}

void WarpView::setMesh(const cir::Mesh& mesh) {
  m_mesh = mesh;
  m_meshGpuReady = false;
  if (!m_mesh.Valid()) {
    m_indices.clear();
    qWarning() << "Invalid mesh set";
    update();
    return;
  }
  m_indices = cir::BuildGridIndices(m_mesh.grid_w, m_mesh.grid_h);

  if (m_glReady) {
    makeCurrent();
    ensureMeshGpu();
    doneCurrent();
    update();
  }
}

void WarpView::initializeGL() {
  initializeOpenGLFunctions();
  m_glReady = true;
  const GLubyte* glVer = glGetString(GL_VERSION);
  const GLubyte* glVendor = glGetString(GL_VENDOR);
  const GLubyte* glRenderer = glGetString(GL_RENDERER);
  qInfo() << "WarpView GL:"
          << (glVer ? reinterpret_cast<const char*>(glVer) : "unknown")
          << "|"
          << (glVendor ? reinterpret_cast<const char*>(glVendor) : "unknown")
          << "|"
          << (glRenderer ? reinterpret_cast<const char*>(glRenderer) : "unknown");

  glDisable(GL_DEPTH_TEST);
  glDisable(GL_CULL_FACE);

  ensureProgram();

  m_vao.create();
  m_vbo.create();
  m_ibo.create();
  m_meshGpuReady = false;

  ensureStaticInputTexture();
  ensureBlendTexture();
  ensureBlackTexture();
  ensureAdaptiveTexture();

  if (m_mesh.Valid()) ensureMeshGpu();
}

void WarpView::resizeGL(int w, int h) {
  glViewport(0, 0, w, h);
}

void WarpView::ensureProgram() {
  if (m_prog.isLinked()) return;

  QFile vsFile(":/shaders/warp.vert.glsl");
  QFile fsFile(":/shaders/warp.frag.glsl");
  if (!vsFile.open(QIODevice::ReadOnly) || !fsFile.open(QIODevice::ReadOnly)) {
    throw std::runtime_error("Failed to open shader resources");
  }
  const QByteArray vsSrc = vsFile.readAll();
  const QByteArray fsSrc = fsFile.readAll();

  if (!m_prog.addShaderFromSourceCode(QOpenGLShader::Vertex, vsSrc)) {
    throw std::runtime_error(("Vertex shader error: " + m_prog.log()).toStdString());
  }
  if (!m_prog.addShaderFromSourceCode(QOpenGLShader::Fragment, fsSrc)) {
    throw std::runtime_error(("Fragment shader error: " + m_prog.log()).toStdString());
  }
  if (!m_prog.link()) {
    throw std::runtime_error(("Shader link error: " + m_prog.log()).toStdString());
  }
}

void WarpView::ensureMeshGpu() {
  if (!m_mesh.Valid()) return;
  if (m_indices.empty()) return;
  if (!m_prog.isLinked()) return;

  if (!m_vao.isCreated()) m_vao.create();
  if (!m_vbo.isCreated()) m_vbo.create();
  if (!m_ibo.isCreated()) m_ibo.create();
  QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);

  m_vbo.bind();
  m_vbo.allocate(m_mesh.vertices.data(), (int)(m_mesh.vertices.size() * sizeof(cir::MeshVertex)));

  m_ibo.bind();
  m_ibo.allocate(m_indices.data(), (int)(m_indices.size() * sizeof(uint32_t)));

  m_prog.bind();
  m_prog.setUniformValue("u_viewScaleX", 1.0f);
  m_prog.setUniformValue("u_viewOffsetX", 0.0f);
  m_prog.enableAttributeArray(0);
  m_prog.enableAttributeArray(1);
  m_prog.setAttributeBuffer(0, GL_FLOAT, offsetof(cir::MeshVertex, pos_x), 2, sizeof(cir::MeshVertex));
  m_prog.setAttributeBuffer(1, GL_FLOAT, offsetof(cir::MeshVertex, u), 2, sizeof(cir::MeshVertex));
  m_prog.release();

  m_vbo.release();
  m_ibo.release();
  m_meshGpuReady = true;
}

void WarpView::ensureStaticInputTexture() {
  if (!m_useTestPattern && !m_forcePatternFallback) return;
  if (m_inputTex && !m_inputFromVideo) return;
  if (m_inputTex) glDeleteTextures(1, &m_inputTex);
  m_inputFromVideo = false;
  m_uploadedFrame.reset();

  const QImage img = makeTestPatternImage(1024, 1024).convertToFormat(QImage::Format_RGBA8888);
  m_inputW = img.width();
  m_inputH = img.height();
  m_inputIsHdr = false;
  m_inputTex = CreateTextureRGBA8(m_inputW, m_inputH, img.constBits(), m_useMipmap);
  if (m_useMipmap) {
    glBindTexture(GL_TEXTURE_2D, m_inputTex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
}

QImage WarpView::makeTestPatternImage(int w, int h) const {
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

  p.setPen(QPen(QColor(0, 200, 200, 180), 2));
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
  p.drawText(20, 44, "calibration_ir - TEST PATTERN (fallback active)");
  p.end();
  return img;
}

void WarpView::ensureBlendTexture() {
  if (!m_hasBlendMask) return;
  if (m_blendTex) return;
  if (m_blendImg.isNull()) return;
  m_blendTex = CreateTextureR8FromImage(m_blendImg, m_useMipmap);
  if (m_useMipmap) {
    glBindTexture(GL_TEXTURE_2D, m_blendTex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
}

void WarpView::ensureBlackTexture() {
  if (!m_hasBlackMask) return;
  if (m_blackTex) return;
  if (m_blackImg.isNull()) return;
  m_blackTex = CreateTextureR8FromImage(m_blackImg, false);
}

void WarpView::ensureGainTexture() {
  if (!m_hasGainMap) return;
  if (m_gainTex) return;
  if (m_gainImg.isNull()) return;

  // If the source is already 16-bit grayscale, keep it.
  if (m_gainImg.format() == QImage::Format_Grayscale16) {
    m_gainTex = CreateTextureR16FromImage(m_gainImg);
  } else {
    // Try to convert to 16-bit; if Qt plugin can't, fall back to 8-bit.
    QImage g16 = m_gainImg.convertToFormat(QImage::Format_Grayscale16);
    if (!g16.isNull()) {
      m_gainTex = CreateTextureR16FromImage(g16);
    } else {
      m_gainTex = CreateTextureR8FromImage(m_gainImg, false);
    }
  }
}

void WarpView::ensureAdaptiveTexture() {
  if (!m_hasAdaptive) return;
  if (m_adaptiveTex) return;
  if (m_adaptiveImg.isNull()) return;
  m_adaptiveTex = CreateTextureR8FromImage(m_adaptiveImg, false);
}

bool WarpView::uploadVideoFrameIfNeeded() {
  auto frame = m_video->LatestFrame();
  if (!frame) return false;
  if (m_inputTex && m_uploadedFrame.lock() == frame) return true;

  const int w = frame->width;
  const int h = frame->height;
  const bool isHdr = (frame->format == cir::video::VideoPixelFormat::RGBA16 && !frame->rgba16.empty());
  const void* data = isHdr ? static_cast<const void*>(frame->rgba16.data())
                           : static_cast<const void*>(frame->rgba.data());
  if (!data) return false;

  if (!m_inputTex || m_inputW != w || m_inputH != h || m_inputIsHdr != isHdr) {
    if (m_inputTex) { glDeleteTextures(1, &m_inputTex); m_inputTex = 0; }
    m_inputW = w; m_inputH = h; m_inputIsHdr = isHdr;
    if (isHdr) {
      m_inputTex = CreateTextureRGBA16(w, h, data, m_useMipmap);
    } else {
      m_inputTex = CreateTextureRGBA8(w, h, data, m_useMipmap);
    }
  } else {
    if (isHdr) {
      UpdateTextureRGBA16(m_inputTex, w, h, data, m_useMipmap);
    } else {
      UpdateTextureRGBA8(m_inputTex, w, h, data, m_useMipmap);
    }
  }
  if (m_useMipmap) {
    glBindTexture(GL_TEXTURE_2D, m_inputTex);
    glGenerateMipmap(GL_TEXTURE_2D);
    glBindTexture(GL_TEXTURE_2D, 0);
  }
  m_inputFromVideo = true;
  m_uploadedFrame = frame;
  return m_inputTex != 0;
}

void WarpView::paintGL() {
  glClearColor(0.0f, 0.0f, 0.0f, 1.0f);
  glClear(GL_COLOR_BUFFER_BIT);

  if (!m_mesh.Valid() || m_indices.empty()) return;
  if (!m_glReady || !m_prog.isLinked()) return;
  if (!m_vao.isCreated() || !m_vbo.isCreated() || !m_ibo.isCreated()) return;
  if (!m_meshGpuReady) {
    ensureMeshGpu();
    if (!m_meshGpuReady) return;
  }

  // Input selection priority: video if running, else test pattern if enabled
  if (m_video && m_video->IsRunning() && !m_forcePatternFallback) {
    if (!uploadVideoFrameIfNeeded()) return;
  } else if (m_useTestPattern || m_forcePatternFallback) {
    ensureStaticInputTexture();
  } else {
    return;
  }

  if (!m_inputTex) return;

  if (m_hasBlendMask) ensureBlendTexture();
  if (m_hasBlackMask) ensureBlackTexture();
  if (m_hasGainMap) ensureGainTexture();
  if (m_hasAdaptive) ensureAdaptiveTexture();

  QOpenGLVertexArrayObject::Binder vaoBinder(&m_vao);
  // Some drivers require an explicit element-buffer bind before indexed draw.
  m_ibo.bind();

  m_prog.bind();

  // Bind textures
  glActiveTexture(GL_TEXTURE0);
  glBindTexture(GL_TEXTURE_2D, m_inputTex);
  m_prog.setUniformValue("u_input", 0);

  glActiveTexture(GL_TEXTURE1);
  glBindTexture(GL_TEXTURE_2D, m_blendTex ? m_blendTex : m_inputTex);
  m_prog.setUniformValue("u_blend", 1);

  glActiveTexture(GL_TEXTURE2);
  glBindTexture(GL_TEXTURE_2D, m_blackTex ? m_blackTex : m_inputTex);
  m_prog.setUniformValue("u_blackMask", 2);

  glActiveTexture(GL_TEXTURE3);
  glBindTexture(GL_TEXTURE_2D, m_gainTex ? m_gainTex : m_inputTex);
  m_prog.setUniformValue("u_gain", 3);

  glActiveTexture(GL_TEXTURE4);
  glBindTexture(GL_TEXTURE_2D, m_adaptiveTex ? m_adaptiveTex : m_inputTex);
  m_prog.setUniformValue("u_adaptive", 4);

  m_prog.setUniformValue("u_blendGamma", m_blendGamma);
  m_prog.setUniformValue("u_blendMode", (int)m_blendMode);
  m_prog.setUniformValue("u_mbLowLod", m_mbLowLod);
  m_prog.setUniformValue("u_mbHighSharpness", m_mbHighSharpness);
  m_prog.setUniformValue("u_poissonMix", m_poissonMix);
  m_prog.setUniformValue("u_brightness", m_brightness);
  m_prog.setUniformValue("u_blackLift", m_blackLift);
  m_prog.setUniformValue("u_channelEnabled", m_enabled ? 1 : 0);
  m_prog.setUniformValue("u_hasBlackMask", m_hasBlackMask ? 1 : 0);
  m_prog.setUniformValue("u_hasBlendMask", m_hasBlendMask ? 1 : 0);
  m_prog.setUniformValue("u_hasGainMap", m_hasGainMap ? 1 : 0);
  m_prog.setUniformValue("u_hasAdaptive", m_hasAdaptive ? 1 : 0);
  m_prog.setUniformValue("u_gainMin", m_gainMin);
  m_prog.setUniformValue("u_gainMax", m_gainMax);
  m_prog.setUniformValue("u_adaptiveStrength", m_adaptiveStrength);
  m_prog.setUniformValue("u_adaptiveMode", m_adaptiveMode);

  QMatrix3x3 CM;
  CM(0,0)=m_colorM[0]; CM(0,1)=m_colorM[1]; CM(0,2)=m_colorM[2];
  CM(1,0)=m_colorM[3]; CM(1,1)=m_colorM[4]; CM(1,2)=m_colorM[5];
  CM(2,0)=m_colorM[6]; CM(2,1)=m_colorM[7]; CM(2,2)=m_colorM[8];
  m_prog.setUniformValue("u_colorM", CM);
  m_prog.setUniformValue("u_colorOffset", QVector3D(m_colorOffset[0], m_colorOffset[1], m_colorOffset[2]));
  m_prog.setUniformValue("u_hasColor", m_hasColor ? 1 : 0);

  // No overlays in single-channel view
  m_prog.setUniformValue("u_overlayMode", 0);
  m_prog.setUniformValue("u_overlayTint", QVector3D(0.0f, 0.0f, 0.0f));
  m_prog.setUniformValue("u_overlayMix", 0.0f);

  glDrawElements(GL_TRIANGLES, (GLsizei)m_indices.size(), GL_UNSIGNED_INT, nullptr);
  m_ibo.release();

  m_prog.release();
}

void WarpView::timerEvent(QTimerEvent*) {
  if (!isVisible() || m_forcePatternFallback || !m_video || !m_video->IsRunning()) return;
  const auto frame = m_video->LatestFrame();
  if (frame && m_uploadedFrame.lock() != frame) update();
}

} // namespace runtime_player
