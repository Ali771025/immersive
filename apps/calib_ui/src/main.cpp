#include <QApplication>
#include "MainWindow.hpp"

int main(int argc, char** argv) {
  QApplication app(argc, argv);
  QApplication::setStyle("Fusion");
  calib_ui::MainWindow w;
  w.resize(1250, 780);
  w.show();
  return app.exec();
}
