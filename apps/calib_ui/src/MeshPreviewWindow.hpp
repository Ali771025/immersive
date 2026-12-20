#pragma once

#include <QOpenGLWidget>
#include <QOpenGLShaderProgram>
#include <QOpenGLBuffer>
#include <QOpenGLVertexArrayObject>
#include <QOpenGLFunctions_3_2_Core>
#include <QOpenGLTexture>
#include <QImage>
#include <QTimer>
#include <vector>

#include <cir/Mesh.hpp>
#include <cir/Types.hpp>

namespace calib_ui {

/**
 * @brief پنجره پیش‌نمایش فول‌اسکرین مش روی پروژکتور
 * 
 * این ویجت OpenGL روی یک صفحه نمایش (پروژکتور) فول‌اسکرین می‌شود
 * و مش وارپ را با تصویر ویدیو/تست‌پترن به صورت زنده نمایش می‌دهد.
 * 
 * قابلیت‌ها:
 * - نمایش فول‌اسکرین روی هر صفحه دلخواه
 * - وارپ زنده با شیدر OpenGL (مثل runtime_player)
 * - نمایش grid مش به صورت overlay
 * - هایلایت نقطه فعال در حین ویرایش
 * - پشتیبانی از blend mask
 * - نمایش تصویر ویدیو یا تست‌پترن (checkerboard/grid)
 */
class MeshPreviewWindow : public QOpenGLWidget, protected QOpenGLFunctions_3_2_Core {
    Q_OBJECT

public:
    enum class TestPattern {
        None,           // فقط رنگ خاکستری
        Checkerboard,   // شطرنجی سیاه/سفید
        Grid,           // خطوط عمودی/افقی
        ColorBars,      // نوارهای رنگی
        Video           // فریم ویدیو واقعی
    };

    explicit MeshPreviewWindow(QWidget* parent = nullptr);
    ~MeshPreviewWindow() override;

    // تنظیم صفحه نمایش (پروژکتور)
    void setTargetScreen(int screenIndex);
    void setOutputResolution(int width, int height);

    // داده‌های مش و بافت
    void setMesh(const cir::Mesh& mesh);
    void setBlendMask(const QImage& mask);
    void setVideoFrame(const QImage& frame);
    void setTestPattern(TestPattern pattern);

    // کنترل نمایش
    void setGridVisible(bool visible);
    void setGridColor(const QColor& color);
    void setGridLineWidth(float width);
    void setActiveVertex(int index);
    void setActiveVertexColor(const QColor& color);
    void setActiveVertexSize(float size);

    // کنترل پنجره
    void showOnProjector();
    void hideFromProjector();

signals:
    void closed();

protected:
    void initializeGL() override;
    void resizeGL(int w, int h) override;
    void paintGL() override;
    void closeEvent(QCloseEvent* event) override;
    void keyPressEvent(QKeyEvent* event) override;

private:
    struct WarpVertex {
        float pos_x, pos_y;    // مختصات وارپ‌شده (NDC)
        float uv_x, uv_y;      // مختصات بافت اصلی
    };

    void buildWarpGeometry();
    void rebuildWarpBuffers();
    void generateTestPatternTexture();
    void updateVideoTexture();
    void updateBlendTexture();
    void drawWarpedContent();
    void drawGridOverlay();
    void drawActiveVertex();

    // OpenGL resources
    bool m_glReady = false;
    
    // Warp shader (برای رندر تصویر وارپ‌شده)
    QOpenGLShaderProgram m_warpShader;
    QOpenGLVertexArrayObject m_warpVao;
    QOpenGLBuffer m_warpVbo;
    QOpenGLBuffer m_warpIbo;
    // Grid shader (برای رسم خطوط مش)
    QOpenGLShaderProgram m_gridShader;
    QOpenGLVertexArrayObject m_gridVao;
    QOpenGLBuffer m_gridVbo;
    
    // Point shader (برای نقطه فعال)
    QOpenGLShaderProgram m_pointShader;
    QOpenGLVertexArrayObject m_pointVao;
    QOpenGLBuffer m_pointVbo;

    // Textures
    GLuint m_videoTexture = 0;
    GLuint m_blendTexture = 0;
    QImage m_currentFrame;
    QImage m_blendMask;
    QImage m_currentVideoFrame;

    // Mesh data
    cir::Mesh m_mesh;
    std::vector<WarpVertex> m_warpVertices;
    std::vector<uint32_t> m_warpIndices;
    std::vector<float> m_gridLines;      // x,y pairs
    std::vector<float> m_activePoint;    // x,y

    // Display settings
    int m_targetScreen = -1;
    int m_outputWidth = 1920;
    int m_outputHeight = 1080;
    TestPattern m_testPattern = TestPattern::Grid;
    
    bool m_gridVisible = true;
    QColor m_gridColor = QColor(0, 255, 100, 200);
    float m_gridLineWidth = 2.0f;
    
    int m_activeVertex = -1;
    QColor m_activeVertexColor = QColor(255, 50, 50);
    float m_activeVertexSize = 12.0f;

    // Animation timer (برای ویدیو یا انیمیشن تست‌پترن)
    QTimer* m_refreshTimer = nullptr;
};

} // namespace calib_ui
