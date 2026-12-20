#include "ProjectEditorWidget.hpp"

#include <QApplication>
#include <QSpinBox>
#include <cstdlib>
#include <iostream>

static void require(bool condition, const char* message) {
  if (!condition) {
    std::cerr << message << '\n';
    std::exit(2);
  }
}

int main(int argc, char** argv) {
  qputenv("QT_QPA_PLATFORM", "offscreen");
  QApplication app(argc, argv);
  calib_ui::ProjectEditorWidget editor;

  cir::Project project;
  project.channels.resize(2);
  project.channels[0].id = "left";
  project.channels[0].output.width = 1920;
  project.channels[1].id = "right";
  project.channels[1].output.width = 1600;
  project.channels[1].output.screen_index = 2;

  int changeCount = 0;
  QObject::connect(&editor, &calib_ui::ProjectEditorWidget::projectChanged, [&] { ++changeCount; });
  editor.setActiveChannel(project, 1);
  auto* width = editor.findChild<QSpinBox*>("OutputWidth");
  require(width && width->value() == 1600, "Editor did not show the selected channel");
  require(changeCount == 0, "Loading channel settings emitted a user-edit signal");

  width->setValue(1536);
  const auto edited = editor.project();
  require(changeCount == 1, "Changing output width did not emit a single edit signal");
  require(edited.channels[0].id == "left" && edited.channels[0].output.width == 1920,
          "Editing the second channel changed the first channel");
  const auto& channel = edited.channels[1];
  require(channel.id == "right" && channel.output.width == 1536 && channel.output.screen_index == 2,
          "Edited channel binding did not round-trip");
  require(channel.blend.adaptive.map_path.empty() && channel.color.lut3d_path.empty() && channel.black.map_path.empty(),
          "Editor introduced a reference to an optional asset");
}
