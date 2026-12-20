// MeshPreviewController.cpp
#include "MeshPreviewController.hpp"
#include <QScreen>
#include <QGuiApplication>
#include <QApplication>

MeshPreviewController::MeshPreviewController(QObject* parent)
    : QObject(parent) {}

void MeshPreviewController::openPreviewsForProject(
    const cir::Project& project,
    const std::vector<cir::Mesh>& meshes)
{
    closeAllPreviews();

const auto screens = QGuiApplication::screens();

    for (size_t i = 0; i < project.channels.size(); ++i) {
        const auto& ch = project.channels[i];

        if (ch.output.screen_index < 0 ||
            ch.output.screen_index >= screens.size())
            continue;

        // سازنده بدون ورودی چون فقط QWidget* می‌گیرد
        auto window = std::make_unique<calib_ui::MeshPreviewWindow>();

        // ست کردن mesh
        if (i < meshes.size())
            window->setMesh(meshes[i]);

        window->setGridVisible(true);

        // قرار دادن روی مانیتور درست
        QScreen* scr = screens[ch.output.screen_index];
        window->setGeometry(scr->geometry());

        if (ch.output.fullscreen)
            window->showFullScreen();
        else
            window->show();

        // ذخیره در لیست
        ChannelPreview cp;
        cp.channelIdx = i;
        cp.screenIndex = ch.output.screen_index;
        cp.window = std::move(window);

        m_previews.push_back(std::move(cp));
    }
}


void MeshPreviewController::closeAllPreviews() {
    for (auto& preview : m_previews) {
        if (preview.window)
            preview.window->close();
    }
    m_previews.clear();
}

void MeshPreviewController::updateChannelMesh(int channelIdx, const cir::Mesh& mesh) {
    for (auto& preview : m_previews) {
        if (preview.channelIdx == channelIdx) {
            preview.window->setMesh(mesh);
            break;
        }
    }
}

void MeshPreviewController::setActiveChannel(int channelIdx, int vertexIdx) {
    m_activeChannelIdx = channelIdx;
    
    for (auto& preview : m_previews) {
        if (preview.channelIdx == channelIdx) {
            preview.window->setActiveVertex(vertexIdx);
        } else {
            preview.window->setActiveVertex(-1); // غیرفعال کردن بقیه
        }
    }
}
