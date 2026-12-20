set(APP_NAME calib_ui)

find_package(Qt5 REQUIRED COMPONENTS Widgets Gui)

# Used directly by AutoAssistWidget and optional helpers.
find_package(OpenCV QUIET)

set(SOURCES
  ../common/workspace.qrc
  src/main.cpp
  src/MainWindow.hpp
  src/MainWindow.cpp
  src/MeshEditorWidget.hpp
  src/MeshPreviewWindow.cpp
  src/ProjectEditorWidget.hpp
  src/ProjectEditorWidget.cpp
  src/MeshPreviewController.cpp
  src/MeshPreviewController.hpp
  src/MeshEditorWidget.hpp
  src/MeshEditorWidget.cpp
  src/MeshEditor3DWidget.hpp
  src/MeshEditor3DWidget.cpp

  src/BlendMaskToolWidget.hpp
  src/BlendMaskToolWidget.cpp

  src/BlendMultiProjectorWidget.hpp
  src/BlendMultiProjectorWidget.cpp

  src/BezierPathEditorWidget.hpp
  src/BezierPathEditorWidget.cpp

  src/AutoAssistWidget.hpp
  src/AutoAssistWidget.cpp

  src/RealtimeCalibWidget.hpp
  src/RealtimeCalibWidget.cpp

  # Phase 7
  src/PatternWindow.hpp
  src/PatternWindow.cpp
  src/StructuredLightWidget.hpp
  src/StructuredLightWidget.cpp

  src/AiAssistWidget.hpp
  src/AiAssistWidget.cpp
)

add_executable(${APP_NAME} ${SOURCES})
set_target_properties(${APP_NAME} PROPERTIES AUTORCC ON)

target_link_libraries(${APP_NAME} PRIVATE
  Qt5::Widgets
  Qt5::Gui
  cir_core
  cir_video
  cir_calib
  cir_ai
  EGL
  GLESv2
)

target_include_directories(${APP_NAME} PRIVATE
  ${CMAKE_SOURCE_DIR}/libs/cir_core/include
  ${CMAKE_SOURCE_DIR}/libs/cir_video/include
  ${CMAKE_SOURCE_DIR}/libs/cir_calib/include
)

if (OpenCV_FOUND)
  target_compile_definitions(${APP_NAME} PRIVATE CIR_HAS_OPENCV=1)
  target_include_directories(${APP_NAME} PRIVATE ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(${APP_NAME} PRIVATE ${OpenCV_LIBS})
else()
  target_compile_definitions(${APP_NAME} PRIVATE CIR_HAS_OPENCV=0)
endif()

set_target_properties(${APP_NAME} PROPERTIES
  AUTOMOC ON
  AUTOUIC ON
  AUTORCC ON
)
