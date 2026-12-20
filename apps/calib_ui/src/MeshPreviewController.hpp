// MeshPreviewController.hpp — مدیریت پنجره‌های preview چند کاناله
#pragma once
#include <QObject>
#include <vector>
#include <memory>
#include "MeshPreviewWindow.hpp"
#include <cir/Types.hpp>
#include <QScreen>
#include <QGuiApplication>
#include <QApplication>

class MeshPreviewController : public QObject {
    Q_OBJECT
public:
    explicit MeshPreviewController(QObject* parent = nullptr);
    
    // باز/بسته کردن preview برای همه کانال‌ها
    void openPreviewsForProject(const cir::Project& project,const std::vector<cir::Mesh>& meshes);
    void closeAllPreviews();
    
    // به‌روزرسانی مش یک کانال خاص
    void updateChannelMesh(int channelIdx, const cir::Mesh& mesh);
    
    // هایلایت vertex فعال در کانال فعال
    void setActiveChannel(int channelIdx, int vertexIdx = -1);

private:
    struct ChannelPreview {
        int channelIdx;
        int screenIndex;
    std::unique_ptr<calib_ui::MeshPreviewWindow> window;
    };
    
    std::vector<ChannelPreview> m_previews;
    int m_activeChannelIdx = -1;
};
