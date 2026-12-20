#include "MeshPreviewWindow.hpp"

#include <QScreen>
#include <QGuiApplication>
#include <QKeyEvent>
#include <QCloseEvent>
#include <QOpenGLContext>
#include <cmath>
#include <algorithm>

namespace calib_ui {

static constexpr float kPi = 3.14159265359f;

MeshPreviewWindow::MeshPreviewWindow(QWidget* parent)
    : QOpenGLWidget(parent),
      m_warpVbo(QOpenGLBuffer::VertexBuffer),
      m_warpIbo(QOpenGLBuffer::IndexBuffer),
      m_gridVbo(QOpenGLBuffer::VertexBuffer),
      m_pointVbo(QOpenGLBuffer::VertexBuffer) {
    
    // پنجره بدون حاشیه و همیشه روی بقیه
    setWindowFlags(Qt::Window | Qt::FramelessWindowHint | Qt::WindowStaysOnTopHint);
    setAttribute(Qt::WA_DeleteOnClose, false);
    
    // تایمر برای رفرش (60 FPS)
    m_refreshTimer = new QTimer(this);
    connect(m_refreshTimer, &QTimer::timeout, this, QOverload<>::of(&QWidget::update));
    m_refreshTimer->setInterval(16); // ~60 FPS
}

MeshPreviewWindow::~MeshPreviewWindow() {
    if (!m_glReady) return;
    
    makeCurrent();
    
    m_warpVao.destroy();
    m_warpVbo.destroy();
    m_warpIbo.destroy();
    m_gridVao.destroy();
    m_gridVbo.destroy();
    m_pointVao.destroy();
    m_pointVbo.destroy();
    
    if (m_videoTexture) glDeleteTextures(1, &m_videoTexture);
    if (m_blendTexture) glDeleteTextures(1, &m_blendTexture);
    
    m_warpShader.removeAllShaders();
    m_gridShader.removeAllShaders();
    m_pointShader.removeAllShaders();
    
    doneCurrent();
}

void MeshPreviewWindow::setTargetScreen(int screenIndex) {
    m_targetScreen = screenIndex;
}

void MeshPreviewWindow::setOutputResolution(int width, int height) {
    m_outputWidth = width;
    m_outputHeight = height;
}

void MeshPreviewWindow::showOnProjector() {
    QList<QScreen*> screens = QGuiApplication::screens();
    
    if (m_targetScreen >= 0 && m_targetScreen < screens.size()) {
        QScreen* targetScreen = screens[m_targetScreen];
        QRect geo = targetScreen->geometry();
        
        setGeometry(geo);
        showFullScreen();
    } else {
        // اگر screen index نامعتبر بود، روی صفحه اصلی نمایش بده
        showFullScreen();
    }
    
    m_refreshTimer->start();
}

void MeshPreviewWindow::hideFromProjector() {
    m_refreshTimer->stop();
    hide();
}

void MeshPreviewWindow::closeEvent(QCloseEvent* event) {
    hideFromProjector();
    emit closed();
    event->accept();
}

void MeshPreviewWindow::keyPressEvent(QKeyEvent* event) {
    // ESC برای بستن پنجره
    if (event->key() == Qt::Key_Escape) {
        close();
        return;
    }
    
    // G برای toggle کردن grid
    if (event->key() == Qt::Key_G) {
        setGridVisible(!m_gridVisible);
        return;
    }
    
    QOpenGLWidget::keyPressEvent(event);
}

void MeshPreviewWindow::setMesh(const cir::Mesh& mesh) {
    m_mesh = mesh;
    buildWarpGeometry();
    
    if (m_glReady) {
        makeCurrent();
        rebuildWarpBuffers();
        doneCurrent();
    }
    
    update();
}

void MeshPreviewWindow::setBlendMask(const QImage& mask) {
    m_blendMask = mask;
    
    if (m_glReady) {
        makeCurrent();
        updateBlendTexture();
        doneCurrent();
    }
    
    update();
}

void MeshPreviewWindow::setVideoFrame(const QImage& frame) {
    m_currentFrame = frame;
    m_testPattern = TestPattern::Video;
    
    if (m_glReady) {
        makeCurrent();
        updateVideoTexture();
        doneCurrent();
    }
    
    update();
}

void MeshPreviewWindow::setTestPattern(TestPattern pattern) {
    m_testPattern = pattern;
    
    if (m_glReady) {
        makeCurrent();
        generateTestPatternTexture();
        doneCurrent();
    }
    
    update();
}

void MeshPreviewWindow::setGridVisible(bool visible) {
    m_gridVisible = visible;
    update();
}

void MeshPreviewWindow::setGridColor(const QColor& color) {
    m_gridColor = color;
    update();
}

void MeshPreviewWindow::setGridLineWidth(float width) {
    m_gridLineWidth = width;
    update();
}

void MeshPreviewWindow::setActiveVertex(int index) {
    m_activeVertex = index;
    if (m_glReady && index >= 0 && index < static_cast<int>(m_mesh.vertices.size())) {
        const auto& v = m_mesh.vertices[index];
        m_activePoint = {v.pos_x, v.pos_y};
        
        makeCurrent();
        m_pointVbo.bind();
        m_pointVbo.allocate(m_activePoint.data(), m_activePoint.size() * sizeof(float));
        m_pointVbo.release();
        doneCurrent();
    }
    
    update();
}

void MeshPreviewWindow::setActiveVertexColor(const QColor& color) {
    m_activeVertexColor = color;
    update();
}

void MeshPreviewWindow::setActiveVertexSize(float size) {
    m_activeVertexSize = size;
    update();
}

} // namespace calib_ui
// ادامه MeshPreviewWindow.cpp

namespace calib_ui {

// شیدرهای دقیقاً مشابه runtime_player
static const char* kWarpVertexShader = R"(
#version 330 core
layout(location=0) in vec2 a_pos_ndc;
layout(location=1) in vec2 a_in_uv;

out vec2 v_in_uv;
out vec2 v_out_uv;

void main() {
  v_in_uv = a_in_uv;
  
  float out_u = (a_pos_ndc.x + 1.0) * 0.5;
  float out_v = (1.0 - a_pos_ndc.y) * 0.5;
  v_out_uv = vec2(out_u, out_v);
  
  gl_Position = vec4(a_pos_ndc, 0.0, 1.0);
}
)";

static const char* kWarpFragmentShader = R"(
#version 330 core
in vec2 v_in_uv;
in vec2 v_out_uv;

out vec4 o_color;

uniform sampler2D u_input;
uniform sampler2D u_blend;
uniform float u_blendGamma;
uniform float u_brightness;

void main() {
  vec4 base = texture(u_input, v_in_uv);
  float blendFactor = texture(u_blend, v_out_uv).r;
  blendFactor = pow(blendFactor, u_blendGamma);
  
  vec3 color = base.rgb * blendFactor * u_brightness;
  o_color = vec4(color, base.a);
}
)";

// شیدر برای رسم خطوط grid
static const char* kGridVertexShader = R"(
#version 330 core
layout(location=0) in vec2 a_pos;

void main() {
  gl_Position = vec4(a_pos, 0.0, 1.0);
}
)";

static const char* kGridFragmentShader = R"(
#version 330 core
out vec4 o_color;

uniform vec4 u_color;

void main() {
  o_color = u_color;
}
)";

// شیدر برای نقطه فعال
static const char* kPointVertexShader = R"(
#version 330 core
layout(location=0) in vec2 a_pos;

uniform float u_pointSize;

void main() {
  gl_Position = vec4(a_pos, 0.0, 1.0);
  gl_PointSize = u_pointSize;
}
)";

static const char* kPointFragmentShader = R"(
#version 330 core
out vec4 o_color;

uniform vec4 u_color;

void main() {
  vec2 coord = gl_PointCoord - vec2(0.5);
  if (length(coord) > 0.5) discard;
  o_color = u_color;
}
)";

void MeshPreviewWindow::initializeGL() {
    initializeOpenGLFunctions();
    glClearColor(0.1f, 0.1f, 0.1f, 1.0f);
    glEnable(GL_BLEND);
    glBlendFunc(GL_SRC_ALPHA, GL_ONE_MINUS_SRC_ALPHA);
    glEnable(GL_PROGRAM_POINT_SIZE);
    
    // کامپایل warp shader
    if (!m_warpShader.addShaderFromSourceCode(QOpenGLShader::Vertex, kWarpVertexShader)) {
        qWarning() << "Warp vertex shader failed:" << m_warpShader.log();return;
    }
    if (!m_warpShader.addShaderFromSourceCode(QOpenGLShader::Fragment, kWarpFragmentShader)) {
        qWarning() << "Warp fragment shader failed:" << m_warpShader.log();
        return;
    }
    if (!m_warpShader.link()) {
        qWarning() << "Warp shader link failed:" << m_warpShader.log();
        return;
    }
    
    // کامپایل grid shader
    if (!m_gridShader.addShaderFromSourceCode(QOpenGLShader::Vertex, kGridVertexShader)) {
        qWarning() << "Grid vertex shader failed:" << m_gridShader.log();
        return;
    }
    if (!m_gridShader.addShaderFromSourceCode(QOpenGLShader::Fragment, kGridFragmentShader)) {
        qWarning() << "Grid fragment shader failed:" << m_gridShader.log();
        return;
    }
    if (!m_gridShader.link()) {
        qWarning() << "Grid shader link failed:" << m_gridShader.log();
        return;
    }
    
    // کامپایل point shader
    if (!m_pointShader.addShaderFromSourceCode(QOpenGLShader::Vertex, kPointVertexShader)) {
        qWarning() << "Point vertex shader failed:" << m_pointShader.log();
        return;
    }
    if (!m_pointShader.addShaderFromSourceCode(QOpenGLShader::Fragment, kPointFragmentShader)) {
        qWarning() << "Point fragment shader failed:" << m_pointShader.log();
        return;
    }
    if (!m_pointShader.link()) {
        qWarning() << "Point shader link failed:" << m_pointShader.log();
        return;
    }
    
    // ساخت VAO/VBO برای warp
    m_warpVao.create();
    m_warpVao.bind();
    
    m_warpVbo.create();
    m_warpVbo.bind();
    m_warpVbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    
    m_warpIbo.create();
    m_warpIbo.bind();
    m_warpIbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, sizeof(WarpVertex), (void*)0);
    glEnableVertexAttribArray(1);
    glVertexAttribPointer(1, 2, GL_FLOAT, GL_FALSE, sizeof(WarpVertex), (void*)(2 * sizeof(float)));
    
    m_warpVao.release();
    
    // ساخت VAO/VBO برای grid
    m_gridVao.create();
    m_gridVao.bind();
    
    m_gridVbo.create();
    m_gridVbo.bind();
    m_gridVbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    
    m_gridVao.release();
    
    // ساخت VAO/VBO برای نقطه فعال
    m_pointVao.create();
    m_pointVao.bind();
    
    m_pointVbo.create();
    m_pointVbo.bind();
    m_pointVbo.setUsagePattern(QOpenGLBuffer::DynamicDraw);
    
    glEnableVertexAttribArray(0);
    glVertexAttribPointer(0, 2, GL_FLOAT, GL_FALSE, 0, nullptr);
    
    m_pointVao.release();
    
    // ساخت بافت‌ها
    glGenTextures(1, &m_videoTexture);
    glGenTextures(1, &m_blendTexture);
    
    // تنظیم بافت پیش‌فرض (سفید)
    glBindTexture(GL_TEXTURE_2D, m_blendTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    unsigned char white[4] = {255, 255, 255, 255};
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, 1, 1, 0, GL_RGBA, GL_UNSIGNED_BYTE, white);
    
    m_glReady = true;
    
    // ساخت geometry اولیه
    if (m_mesh.Valid()) {
        buildWarpGeometry();
        rebuildWarpBuffers();
    } else {
        generateTestPatternTexture();
    }
}

void MeshPreviewWindow::resizeGL(int w, int h) {
    glViewport(0, 0, w, h);
}

void MeshPreviewWindow::paintGL() {
    glClear(GL_COLOR_BUFFER_BIT | GL_DEPTH_BUFFER_BIT);
    
    if (!m_glReady || !m_mesh.Valid()) {
        return;
    }
    
    drawWarpedContent();
    
    if (m_gridVisible) {
        drawGridOverlay();
    }
    
    if (m_activeVertex >= 0 && !m_activePoint.empty()) {
        drawActiveVertex();
    }
}

} // namespace calib_ui
// ادامه MeshPreviewWindow.cpp

namespace calib_ui {

void MeshPreviewWindow::buildWarpGeometry() {
    if (!m_mesh.Valid()) {
        m_warpVertices.clear();
        m_warpIndices.clear();
        m_gridLines.clear();
        return;
    }
    
    // ساخت vertex buffer از MeshVertex
    m_warpVertices.clear();
    m_warpVertices.reserve(m_mesh.vertices.size());
    
    for (const auto& v : m_mesh.vertices) {
        WarpVertex wv;
        wv.pos_x = v.pos_x;
        wv.pos_y = v.pos_y;
        wv.uv_x = v.u;
        wv.uv_y = v.v;
        m_warpVertices.push_back(wv);
    }
    
    // ساخت index buffer
    m_warpIndices = cir::BuildGridIndices(m_mesh.grid_w, m_mesh.grid_h);
    
    // ساخت خطوط grid
    m_gridLines.clear();
    
    // خطوط افقی
    for (int y = 0; y < m_mesh.grid_h; ++y) {
        for (int x = 0; x < m_mesh.grid_w - 1; ++x) {
            int idx0 = cir::VertexIndex(x, y, m_mesh.grid_w);
            int idx1 = cir::VertexIndex(x + 1, y, m_mesh.grid_w);
            
            m_gridLines.push_back(m_mesh.vertices[idx0].pos_x);
            m_gridLines.push_back(m_mesh.vertices[idx0].pos_y);
            m_gridLines.push_back(m_mesh.vertices[idx1].pos_x);
            m_gridLines.push_back(m_mesh.vertices[idx1].pos_y);
        }
    }
    
    // خطوط عمودی
    for (int x = 0; x < m_mesh.grid_w; ++x) {
        for (int y = 0; y < m_mesh.grid_h - 1; ++y) {
            int idx0 = cir::VertexIndex(x, y, m_mesh.grid_w);
            int idx1 = cir::VertexIndex(x, y + 1, m_mesh.grid_w);
            
            m_gridLines.push_back(m_mesh.vertices[idx0].pos_x);
            m_gridLines.push_back(m_mesh.vertices[idx0].pos_y);
            m_gridLines.push_back(m_mesh.vertices[idx1].pos_x);
            m_gridLines.push_back(m_mesh.vertices[idx1].pos_y);
        }
    }
}

void MeshPreviewWindow::rebuildWarpBuffers() {
    if (m_warpVertices.empty() || m_warpIndices.empty()) return;
    
    m_warpVao.bind();
    
    m_warpVbo.bind();
    m_warpVbo.allocate(m_warpVertices.data(), m_warpVertices.size() * sizeof(WarpVertex));
    
    m_warpIbo.bind();
    m_warpIbo.allocate(m_warpIndices.data(), m_warpIndices.size() * sizeof(uint32_t));
    
    m_warpVao.release();
    
    // آپدیت grid buffer
    if (!m_gridLines.empty()) {
        m_gridVbo.bind();
        m_gridVbo.allocate(m_gridLines.data(), m_gridLines.size() * sizeof(float));
        m_gridVbo.release();
    }
}

void MeshPreviewWindow::drawWarpedContent() {
    m_warpShader.bind();
    
    // بایند بافت‌ها
    glActiveTexture(GL_TEXTURE0);
    glBindTexture(GL_TEXTURE_2D, m_videoTexture);
    m_warpShader.setUniformValue("u_input", 0);
    
    glActiveTexture(GL_TEXTURE1);
    glBindTexture(GL_TEXTURE_2D, m_blendTexture);
    m_warpShader.setUniformValue("u_blend", 1);
    
    m_warpShader.setUniformValue("u_blendGamma", 1.0f);
    m_warpShader.setUniformValue("u_brightness", 1.0f);
    
    m_warpVao.bind();
    glDrawElements(GL_TRIANGLES, m_warpIndices.size(), GL_UNSIGNED_INT, nullptr);
    m_warpVao.release();
    
    m_warpShader.release();
}

void MeshPreviewWindow::drawGridOverlay() {
    if (m_gridLines.empty()) return;
    
    glLineWidth(m_gridLineWidth);
    
    m_gridShader.bind();
    m_gridShader.setUniformValue("u_color", QVector4D(
        m_gridColor.redF(),
        m_gridColor.greenF(),
        m_gridColor.blueF(),
        m_gridColor.alphaF()
    ));
    
    m_gridVao.bind();
    glDrawArrays(GL_LINES, 0, m_gridLines.size() / 2);
    m_gridVao.release();
    
    m_gridShader.release();
}

void MeshPreviewWindow::drawActiveVertex() {
    m_pointShader.bind();
    m_pointShader.setUniformValue("u_pointSize", m_activeVertexSize);
    m_pointShader.setUniformValue("u_color", QVector4D(
        m_activeVertexColor.redF(),
        m_activeVertexColor.greenF(),
        m_activeVertexColor.blueF(),
        m_activeVertexColor.alphaF()
    ));
    
    m_pointVao.bind();
    glDrawArrays(GL_POINTS, 0, 1);
    m_pointVao.release();
    
    m_pointShader.release();
}

} // namespace calib_ui
// ادامه MeshPreviewWindow.cpp

namespace calib_ui {

void MeshPreviewWindow::updateVideoTexture() {
    if (m_currentVideoFrame.isNull()) {
        generateTestPatternTexture();
        return;
    }
    
    QImage img = m_currentVideoFrame.convertToFormat(QImage::Format_RGBA8888);
    
    glBindTexture(GL_TEXTURE_2D, m_videoTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(), 
                 0, GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
}

void MeshPreviewWindow::updateBlendTexture() {
    if (m_blendMask.isNull()) return;
    
    QImage img = m_blendMask.convertToFormat(QImage::Format_RGBA8888);
    
    glBindTexture(GL_TEXTURE_2D, m_blendTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_S, GL_CLAMP_TO_EDGE);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_WRAP_T, GL_CLAMP_TO_EDGE);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA, img.width(), img.height(),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, img.bits());
}

void MeshPreviewWindow::generateTestPatternTexture() {
    QImage pattern;

    switch (m_testPattern) {
        case TestPattern::None: {
            pattern = QImage(1, 1, QImage::Format_RGBA8888);
            pattern.fill(Qt::gray);
            break;
        }

        case TestPattern::Checkerboard: {
            pattern = QImage(512, 512, QImage::Format_RGBA8888);
            pattern.fill(Qt::white);
            for (int y = 0; y < 512; y += 64) {
                for (int x = 0; x < 512; x += 64) {
                    if ((x / 64 + y / 64) % 2 == 0) {
                        for (int dy = 0; dy < 64; ++dy) {
                            for (int dx = 0; dx < 64; ++dx) {
                                pattern.setPixelColor(x + dx, y + dy, Qt::black);
                            }
                        }
                    }
                }
            }
            break;
        }

        case TestPattern::Grid: {
            pattern = QImage(512, 512, QImage::Format_RGBA8888);
            pattern.fill(Qt::white);
            for (int i = 0; i < 512; i += 32) {
                for (int j = 0; j < 512; ++j) {
                    pattern.setPixelColor(i, j, Qt::black);
                    pattern.setPixelColor(j, i, Qt::black);
                }
            }
            break;
        }

        case TestPattern::ColorBars: {
            pattern = QImage(512, 512, QImage::Format_RGBA8888);
            QColor colors[] = {Qt::white, Qt::yellow, Qt::cyan, Qt::green,
                               Qt::magenta, Qt::red, Qt::blue, Qt::black};
            for (int x = 0; x < 512; ++x) {
                int idx = (x * 8) / 512;
                for (int y = 0; y < 512; ++y) {
                    pattern.setPixelColor(x, y, colors[idx]);
                }
            }
            break;
        }

        case TestPattern::Video: {
            // این حالت فرضاً از فریم ویدیو استفاده می‌کند
            // اینجا شاید texture از قبل ساخته شده باشد:
            updateVideoTexture();
            return;
        }

        default: {
            pattern = QImage(1, 1, QImage::Format_RGBA8888);
            pattern.fill(Qt::gray);
            break;
        }
    }

    glBindTexture(GL_TEXTURE_2D, m_videoTexture);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MIN_FILTER, GL_LINEAR);
    glTexParameteri(GL_TEXTURE_2D, GL_TEXTURE_MAG_FILTER, GL_LINEAR);
    glTexImage2D(GL_TEXTURE_2D, 0, GL_RGBA,
                 pattern.width(), pattern.height(),
                 0, GL_RGBA, GL_UNSIGNED_BYTE, pattern.bits());
}


// Public setters
// void MeshPreviewWindow::setMesh(const cir::Mesh& mesh) {
//     m_mesh = mesh;
//     if (m_glReady) {
//         buildWarpGeometry();
//         rebuildWarpBuffers();
//     }
// }

// void MeshPreviewWindow::setBlendMask(const QImage& mask) {
//     m_blendMask = mask;
//     if (m_glReady) {
//         makeCurrent();
//         updateBlendTexture();
//         doneCurrent();
//     }
// }

// void MeshPreviewWindow::setVideoFrame(const QImage& frame) {
//     m_currentVideoFrame = frame;
//     if (m_glReady && m_testPattern == TestPattern::Video) {
//         makeCurrent();
//         updateVideoTexture();
//         doneCurrent();
//     }
// }

// void MeshPreviewWindow::setTestPattern(TestPattern pattern) {
//     m_testPattern = pattern;
//     if (m_glReady) {
//         makeCurrent();
//         if (pattern == TestPattern::Video) {
//             updateVideoTexture();
//         } else {
//             generateTestPatternTexture();
//         }
//         doneCurrent();
//     }
// }

// void MeshPreviewWindow::setActiveVertex(int index) {
//     m_activeVertex = index;
    
//     if (index >= 0 && index < static_cast<int>(m_mesh.vertices.size())) {
//         m_activePoint = {m_mesh.vertices[index].pos_x, m_mesh.vertices[index].pos_y};
//         if (m_glReady) {
//             makeCurrent();
//             m_pointVbo.bind();
//             m_pointVbo.allocate(m_activePoint.data(), 2 * sizeof(float));
//             m_pointVbo.release();
//             doneCurrent();
//         }
//     } else {
//         m_activePoint.clear();
//     }
// }

} // namespace calib_ui
// ادامه MeshPreviewWindow.cpp

// namespace calib_ui {

// // void MeshPreviewWindow::setTargetScreen(int screenIndex) {
// //     m_targetScreen = screenIndex;
// // }

// // void MeshPreviewWindow::setOutputResolution(int width, int height) {
// //     m_outputWidth = width;
// //     m_outputHeight = height;
// // }

// void MeshPreviewWindow::showOnProjector() {
//     QList<QScreen*> screens = QGuiApplication::screens();
    
//     if (m_targetScreen < 0 || m_targetScreen >= screens.size()) {
//         qWarning() << "Invalid screen index:" << m_targetScreen;
//         return;
//     }
    
//     QScreen* screen = screens[m_targetScreen];
//     QRect geometry = screen->geometry();
    
//     setGeometry(geometry);
//     showFullScreen();
    
//     m_refreshTimer->start();
// }

// void MeshPreviewWindow::hideFromProjector() {
//     m_refreshTimer->stop();
//     hide();
// }

// void MeshPreviewWindow::closeEvent(QCloseEvent* event) {
//     m_refreshTimer->stop();
    
//     if (m_glReady) {
//         makeCurrent();
        
//         m_warpVao.destroy();
//         m_warpVbo.destroy();
//         m_warpIbo.destroy();
//         m_gridVao.destroy();
//         m_gridVbo.destroy();
//         m_pointVao.destroy();
//         m_pointVbo.destroy();
//         if (m_videoTexture) {
//             glDeleteTextures(1, &m_videoTexture);
//             m_videoTexture = 0;
//         }
//         if (m_blendTexture) {
//             glDeleteTextures(1, &m_blendTexture);
//             m_blendTexture = 0;
//         }
        
//         doneCurrent();
//     }
    
//     QOpenGLWidget::closeEvent(event);
// }

// void MeshPreviewWindow::keyPressEvent(QKeyEvent* event) {
//     if (event->key() == Qt::Key_Escape) {
//         hideFromProjector();
//     } else if (event->key() == Qt::Key_G) {
//         setGridVisible(!m_gridVisible);
//     }
//     QOpenGLWidget::keyPressEvent(event);
// }

// } // namespace calib_ui
