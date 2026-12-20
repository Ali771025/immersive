#include <QApplication>
#include <QCommandLineParser>
#include <QResource>
#include <QSurfaceFormat>
#include <QTimer>
#include <QString>
#include "MainWindow.hpp"
#include "../../common/WorkspaceStyle.hpp"

int main(int argc, char** argv) {
  // Request 10-bit/16-bit capable surfaces when available; fall back silently.
  QSurfaceFormat fmt = QSurfaceFormat::defaultFormat();
  fmt.setRenderableType(QSurfaceFormat::OpenGLES);
  fmt.setVersion(3, 0);
  fmt.setRedBufferSize(10);
  fmt.setGreenBufferSize(10);
  fmt.setBlueBufferSize(10);
  fmt.setAlphaBufferSize(2);
  fmt.setDepthBufferSize(24);
  fmt.setSwapBehavior(QSurfaceFormat::TripleBuffer);
  QSurfaceFormat::setDefaultFormat(fmt);

  QApplication app(argc, argv);
  Q_INIT_RESOURCE(Resources);
  cir::ui::applyWorkspaceStyle(app);

  QCommandLineParser parser;
  parser.setApplicationDescription("calibration_ir runtime_player ");
  parser.addHelpOption();

  QCommandLineOption projectOpt(QStringList() << "p" << "project",
                                "Open project folder at startup.", "projectDir");
  QCommandLineOption watchOpt(QStringList() << "w" << "watch",
                              "Watch project files and auto-reload on changes.");
  QCommandLineOption demoOpt("single-usb-demo", "Open the three-output demo and start its USB camera.");

  parser.addOption(projectOpt);
  parser.addOption(watchOpt);
  parser.addOption(demoOpt);
  parser.process(app);
  if (parser.isSet(demoOpt) && parser.isSet(projectOpt)) {
    parser.showHelp(2);
  }

  std::optional<std::filesystem::path> projectDir;
  if (parser.isSet(projectOpt)) {
    projectDir = std::filesystem::path(parser.value(projectOpt).toStdString());
  }

  bool watchFiles = parser.isSet(watchOpt);

  runtime_player::MainWindow w(projectDir, watchFiles);
  cir::ui::sizeWorkspace(w, {1360, 820});
  w.show();
  if (parser.isSet(demoOpt)) QTimer::singleShot(0, &w, &runtime_player::MainWindow::openSingleUsbDemo);
  return app.exec();
}
