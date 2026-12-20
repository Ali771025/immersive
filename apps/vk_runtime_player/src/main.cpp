#include <QApplication>
#include <QCommandLineParser>
#include <QVulkanInstance>
#include <QMessageBox>
#include <QGuiApplication>
#include <QScreen>

#include "VkWarpWindow.hpp"
#include "../../common/WorkspaceStyle.hpp"

#include <cir/ProjectIO.hpp>
#include <cir/video/PipelineBuilder.hpp>
#include <cir/video/GstDmabufSource.hpp>
#include <cir/Log.hpp>

static void placeWindow(runtime_vk::VkWarpWindow* w, const cir::Channel& ch) {
  const auto screens = QGuiApplication::screens();
  if (ch.output.screen_index >= 0 && ch.output.screen_index < screens.size()) {
    w->setScreen(screens[ch.output.screen_index]);
    const QRect g = screens[ch.output.screen_index]->geometry();
    // Position the window on that screen (important when not fullscreen).
    w->setX(g.x());
    w->setY(g.y());
  }

  if (ch.output.fullscreen) {
    w->showFullScreen();
  } else {
    w->resize(ch.output.width, ch.output.height);
    w->show();
  }
}

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  cir::ui::applyWorkspaceStyle(app);

  QCommandLineParser parser;
  parser.setApplicationDescription("calibration_ir vk_runtime_player (Vulkan: dmabuf NV12 + warp+blend)");
  parser.addHelpOption();

  QCommandLineOption projectOpt(QStringList() << "p" << "project", "Project directory (contains project.cir.json).", "dir");
  QCommandLineOption pipelineOpt(QStringList() << "pipeline", "Override GStreamer pipeline (NV12 dmabuf appsink).", "pipeline");
  QCommandLineOption allOpt(QStringList() << "all-channels", "Open one Vulkan window per channel (multi-output).");
  QCommandLineOption channelOpt(QStringList() << "c" << "channel", "Channel index when not using --all-channels (default 0).", "index", "0");

  parser.addOption(projectOpt);
  parser.addOption(pipelineOpt);
  parser.addOption(allOpt);
  parser.addOption(channelOpt);
  parser.process(app);

  if (!parser.isSet(projectOpt)) {
    QMessageBox::critical(nullptr, "vk_runtime_player", "Missing --project <dir>.");
    return 1;
  }

  const std::filesystem::path projectDir(parser.value(projectOpt).toStdString());
  cir::RotatingLog log(projectDir / "logs" / "vk_runtime_player.log", 5 * 1024 * 1024, 3);
  cir::Project project;
  try {
    project = cir::ProjectIO::LoadFromDir(projectDir);
  } catch (const std::exception& e) {
    log.Write(cir::LogLevel::Error, std::string("Failed to load project: ") + e.what());
    QMessageBox::critical(nullptr, "Project", QString("Failed to load project:\n%1").arg(e.what()));
    return 1;
  }

  QVulkanInstance inst;
  inst.setApiVersion(QVersionNumber(1, 2, 0));
  if (!inst.create()) {
    QMessageBox::critical(nullptr, "Vulkan", "Failed to create Vulkan instance.");
    return 1;
  }

  // Build NV12 dmabuf pipeline (or use override)
  std::string pipeline;
  if (parser.isSet(pipelineOpt)) {
    pipeline = parser.value(pipelineOpt).toStdString();
  } else {
    cir::video::SourceConfig cfg;
    cfg.type = cir::video::SourceType::CSI;
    cfg.width = 1280;
    cfg.height = 720;
    cfg.fps = 30;
    pipeline = cir::video::BuildPipelineNv12Dmabuf(cfg);
  }

  // Start shared dmabuf producer once (all windows consume the same dmabufs)
  auto sharedSrc = std::make_shared<cir::video::GstDmabufSource>();
  std::string err;
  if (!sharedSrc->Start(pipeline, &err)) {
    log.Write(cir::LogLevel::Error, "Failed to start DMABUF pipeline: " + err);
    QMessageBox::critical(nullptr, "GStreamer",
                          "Failed to start DMABUF pipeline:\n" + QString::fromStdString(err) +
                          "\n\nPipeline:\n" + QString::fromStdString(pipeline));
    return 1;
  }

  std::vector<runtime_vk::VkWarpWindow*> windows;

  if (parser.isSet(allOpt)) {
    // Multi-output: one window per channel
    for (int i=0; i<(int)project.channels.size(); ++i) {
      auto* w = new runtime_vk::VkWarpWindow();
      w->setVulkanInstance(&inst);
      w->setSharedDmabufSource(sharedSrc);
      w->setProjectDir(projectDir);
      w->setChannelIndex(i);

      placeWindow(w, project.channels[i]);
      windows.push_back(w);
    }
  } else {
    int idx = parser.value(channelOpt).toInt();
    if (idx < 0) idx = 0;
    if (idx >= (int)project.channels.size()) idx = 0;

    auto* w = new runtime_vk::VkWarpWindow();
    w->setVulkanInstance(&inst);
    w->setSharedDmabufSource(sharedSrc);
    w->setProjectDir(projectDir);
    w->setChannelIndex(idx);

    placeWindow(w, project.channels[idx]);
    windows.push_back(w);
  }

  const int rc = app.exec();

  // Cleanup
  for (auto* w : windows) delete w;
  sharedSrc->Stop();

  return rc;
}
