add_library(cir_calib
  src/GrayCode.cpp
  src/StructuredLightDecoder.cpp
  src/BlendAuto.cpp
  src/Photometric.cpp
  src/ColorCalib.cpp
  src/DriftDetect.cpp
  src/MapIO.cpp
)

target_compile_features(cir_calib PRIVATE cxx_std_17)

target_include_directories(cir_calib PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${CMAKE_SOURCE_DIR}/libs/cir_core/include
)

# Prefer a local CUDA+Qt OpenCV build if available
if (NOT OpenCV_DIR AND EXISTS "/opt/opencv-cuda-qt/lib/cmake/opencv4/OpenCVConfig.cmake")
  set(OpenCV_DIR "/opt/opencv-cuda-qt/lib/cmake/opencv4")
endif()

find_package(OpenCV QUIET)

if (OpenCV_FOUND)
  target_compile_definitions(cir_calib PUBLIC CIR_CALIB_HAS_OPENCV=1)
  # OpenCV types appear in public headers, so surface includes/links to dependents.
  target_include_directories(cir_calib PUBLIC ${OpenCV_INCLUDE_DIRS})
  target_link_libraries(cir_calib PUBLIC ${OpenCV_LIBS})
else()
  target_compile_definitions(cir_calib PUBLIC CIR_CALIB_HAS_OPENCV=0)
endif()
