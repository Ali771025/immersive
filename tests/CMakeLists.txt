# cir tests (simple executables, no external test framework)
# Each test .cpp has its own main().

add_executable(cir_test_graycode test_graycode.cpp)
target_link_libraries(cir_test_graycode PRIVATE cir_calib)
add_test(NAME cir_test_graycode COMMAND cir_test_graycode)

add_executable(cir_test_blend test_blend.cpp)
target_link_libraries(cir_test_blend PRIVATE cir_calib)
add_test(NAME cir_test_blend COMMAND cir_test_blend)

add_executable(cir_test_gain test_gain.cpp)
target_link_libraries(cir_test_gain PRIVATE cir_calib)
add_test(NAME cir_test_gain COMMAND cir_test_gain)

add_executable(cir_test_golden_images test_golden_images.cpp)
target_link_libraries(cir_test_golden_images PRIVATE cir_calib)
add_test(NAME cir_test_golden_images COMMAND cir_test_golden_images)

add_executable(cir_test_perf_fps test_perf_fps.cpp)
target_link_libraries(cir_test_perf_fps PRIVATE cir_video)
add_test(NAME cir_test_perf_fps COMMAND cir_test_perf_fps)

add_executable(cir_test_bundle_export test_bundle_export.cpp)
target_link_libraries(cir_test_bundle_export PRIVATE cir_core)
add_test(NAME cir_test_bundle_export COMMAND cir_test_bundle_export)

if (CIR_BUILD_RUNTIME_PLAYER)
  find_package(Qt5 REQUIRED COMPONENTS Widgets Gui)
  set(runtime_src ${CMAKE_SOURCE_DIR}/apps/runtime_player/src)
  add_executable(cir_test_three_projector
    test_three_projector.cpp
    ${runtime_src}/WarpView.cpp
    ${runtime_src}/WarpView.hpp
    ${runtime_src}/MultiPreviewWidget.cpp
    ${runtime_src}/MultiPreviewWidget.hpp
    ${runtime_src}/Resources.qrc
  )
  target_include_directories(cir_test_three_projector PRIVATE ${runtime_src})
  target_link_libraries(cir_test_three_projector PRIVATE Qt5::Widgets cir_core cir_video EGL GLESv2)
  set_target_properties(cir_test_three_projector PROPERTIES AUTOMOC ON AUTORCC ON)
  add_test(NAME cir_test_three_projector COMMAND cir_test_three_projector)
  set_tests_properties(cir_test_three_projector PROPERTIES SKIP_RETURN_CODE 77 TIMEOUT 35)
endif()

if (CIR_BUILD_CALIB_UI)
  find_package(Qt5 QUIET COMPONENTS Widgets Gui)
  find_package(OpenCV QUIET)
  if (Qt5Widgets_FOUND AND Qt5Gui_FOUND)
    add_executable(cir_test_project_editor
      test_project_editor.cpp
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src/ProjectEditorWidget.cpp
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src/ProjectEditorWidget.hpp
    )
    target_include_directories(cir_test_project_editor PRIVATE ${CMAKE_SOURCE_DIR}/apps/calib_ui/src)
    target_link_libraries(cir_test_project_editor PRIVATE Qt5::Widgets cir_core)
    set_target_properties(cir_test_project_editor PROPERTIES AUTOMOC ON)
    add_test(NAME cir_test_project_editor COMMAND cir_test_project_editor)

    add_executable(cir_test_ai_assist
      test_ai_assist.cpp
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src/AiAssistWidget.hpp
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src/AiAssistWidget.cpp
    )
    if (OpenCV_FOUND)
      target_compile_definitions(cir_test_ai_assist PRIVATE CIR_HAS_OPENCV=1)
    else()
      target_compile_definitions(cir_test_ai_assist PRIVATE CIR_HAS_OPENCV=0)
    endif()
    target_include_directories(cir_test_ai_assist PRIVATE
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src
      ${CMAKE_SOURCE_DIR}/libs/cir_core/include
      ${CMAKE_SOURCE_DIR}/libs/cir_calib/include
      ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(cir_test_ai_assist PRIVATE
      Qt5::Widgets
      Qt5::Gui
      cir_core
      cir_calib
      cir_ai
      ${OpenCV_LIBS}
    )
    set_target_properties(cir_test_ai_assist PROPERTIES
      AUTOMOC ON
      AUTOUIC ON
      AUTORCC ON
    )
    add_test(NAME cir_test_ai_assist COMMAND cir_test_ai_assist)
  endif()

  if (Qt5Widgets_FOUND AND Qt5Gui_FOUND AND OpenCV_FOUND)
    add_executable(cir_test_auto_assist
      test_auto_assist.cpp
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src/AutoAssistWidget.hpp
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src/AutoAssistWidget.cpp
    )
    target_compile_definitions(cir_test_auto_assist PRIVATE CIR_HAS_OPENCV=1)
    target_include_directories(cir_test_auto_assist PRIVATE
      ${CMAKE_SOURCE_DIR}/apps/calib_ui/src
      ${CMAKE_SOURCE_DIR}/libs/cir_core/include
      ${CMAKE_SOURCE_DIR}/libs/cir_video/include
      ${CMAKE_SOURCE_DIR}/libs/cir_calib/include
      ${OpenCV_INCLUDE_DIRS}
    )
    target_link_libraries(cir_test_auto_assist PRIVATE
      Qt5::Widgets
      Qt5::Gui
      cir_core
      cir_video
      cir_calib
      ${OpenCV_LIBS}
    )
    set_target_properties(cir_test_auto_assist PROPERTIES
      AUTOMOC ON
      AUTOUIC ON
      AUTORCC ON
    )
    add_test(NAME cir_test_auto_assist COMMAND cir_test_auto_assist)
  endif()
endif()
