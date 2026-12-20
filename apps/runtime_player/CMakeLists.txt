set(APP_NAME runtime_player)

find_package(Qt5 REQUIRED COMPONENTS Widgets Gui)

add_executable(${APP_NAME}
  src/main.cpp
  src/MainWindow.hpp
  src/MainWindow.cpp
  src/WarpView.hpp
  src/WarpView.cpp
  src/MeshEditor2DWidget.hpp
  src/MeshEditor2DWidget.cpp
  src/MeshEditor3DWidget.hpp
  src/MeshEditor3DWidget.cpp
  src/MultiPreviewWidget.hpp
  src/MultiPreviewWidget.cpp
  src/ChannelOutputWindow.hpp
  src/ChannelOutputWindow.cpp
  src/Resources.qrc
  ../common/workspace.qrc
  shaders/warp.vert.glsl
  shaders/warp.frag.glsl
)

target_link_libraries(${APP_NAME} PRIVATE
  Qt5::Widgets
  Qt5::Gui
  cir_core
  cir_video
  EGL
  GLESv2
)

target_include_directories(${APP_NAME} PRIVATE
  ${CMAKE_SOURCE_DIR}/libs/cir_core/include
  ${CMAKE_SOURCE_DIR}/libs/cir_video/include
)

set_target_properties(${APP_NAME} PROPERTIES
  AUTOMOC ON
  AUTOUIC ON
  AUTORCC ON
)
