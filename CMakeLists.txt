cmake_minimum_required(VERSION 3.20)

project(calibration_ir LANGUAGES C CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if (CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
  add_compile_options(-Wall -Wextra -Wpedantic)
endif()

add_subdirectory(libs/cir_core)
add_subdirectory(libs/cir_video)
add_subdirectory(libs/cir_calib)
add_subdirectory(libs/cir_ai)

option(CIR_BUILD_CALIB_UI "Build Qt calibration UI" ON)
if (CIR_BUILD_CALIB_UI)
  add_subdirectory(apps/calib_ui)
endif()

option(CIR_BUILD_RUNTIME_PLAYER "Build Qt runtime_player app" ON)
if (CIR_BUILD_RUNTIME_PLAYER)
  add_subdirectory(apps/runtime_player)
endif()

# Phase 7+: Optional Vulkan DMABUF runtime (for Jetson zero-copy experiments)
option(CIR_BUILD_VULKAN "Build Vulkan runtime apps" ON)
if (CIR_BUILD_VULKAN)
  add_subdirectory(apps/vk_runtime_player)
endif()


# Tests (Phase 7+)
option(CIR_BUILD_TESTS "Build unit tests" ON)
if (CIR_BUILD_TESTS)
  enable_testing()
  add_subdirectory(tests)
endif()
