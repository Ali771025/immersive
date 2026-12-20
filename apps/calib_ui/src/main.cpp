#include <QApplication>
#include "MainWindow.hpp"
#include "../../common/WorkspaceStyle.hpp"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  cir::ui::applyWorkspaceStyle(app);
  calib_ui::MainWindow w;
  cir::ui::sizeWorkspace(w, {1280, 820});
  w.show();
  return app.exec();
}
