find_package(PkgConfig REQUIRED)
pkg_check_modules(GST REQUIRED
  gstreamer-1.0
  gstreamer-app-1.0
  gstreamer-video-1.0
  gstreamer-allocators-1.0
)
find_package(Threads REQUIRED)

add_library(cir_video STATIC
  src/GstVideoSource.cpp
  src/GstDmabufSource.cpp
  src/DmabufFrame.cpp
  src/PipelineBuilder.cpp
)

target_include_directories(cir_video PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
  ${GST_INCLUDE_DIRS}
)

target_link_libraries(cir_video PUBLIC
  ${GST_LIBRARIES}
  Threads::Threads
)

target_compile_options(cir_video PRIVATE
  ${GST_CFLAGS_OTHER}
)
