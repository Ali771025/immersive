cmake_minimum_required(VERSION 3.16)

set(APP_NAME vk_runtime_player)

find_package(Vulkan QUIET)
if (NOT Vulkan_FOUND)
  message(WARNING "Vulkan not found; skipping vk_runtime_player")
  return()
endif()
find_package(Qt5 REQUIRED COMPONENTS Widgets Gui)

add_executable(${APP_NAME}
  ../common/workspace.qrc
  src/main.cpp
  src/VkWarpWindow.hpp
  src/VkWarpWindow.cpp
  src/VkWarpRenderer.hpp
  src/VkWarpRenderer.cpp
)

target_compile_features(${APP_NAME} PRIVATE cxx_std_17)
set_target_properties(${APP_NAME} PROPERTIES AUTOMOC ON AUTORCC ON)

target_link_libraries(${APP_NAME} PRIVATE
  Qt5::Widgets
  Qt5::Gui
  Vulkan::Vulkan
  cir_core
  cir_video
)

# Optional shader compilation (GLSL -> SPIR-V)
find_program(GLSLANGVALIDATOR glslangValidator)

set(SHADER_DIR ${CMAKE_CURRENT_SOURCE_DIR}/shaders)
set(SHADER_OUT_DIR ${CMAKE_CURRENT_BINARY_DIR}/shaders)
file(MAKE_DIRECTORY ${SHADER_OUT_DIR})

set(VERT_GLSL ${SHADER_DIR}/warp.vert)
set(FRAG_GLSL ${SHADER_DIR}/warp.frag)
set(VERT_SPV ${SHADER_OUT_DIR}/warp.vert.spv)
set(FRAG_SPV ${SHADER_OUT_DIR}/warp.frag.spv)

if (GLSLANGVALIDATOR)
  add_custom_command(OUTPUT ${VERT_SPV}
    COMMAND ${GLSLANGVALIDATOR} -V ${VERT_GLSL} -o ${VERT_SPV}
    DEPENDS ${VERT_GLSL}
    COMMENT "Compiling warp.vert -> SPIR-V"
    VERBATIM)

  add_custom_command(OUTPUT ${FRAG_SPV}
    COMMAND ${GLSLANGVALIDATOR} -V ${FRAG_GLSL} -o ${FRAG_SPV}
    DEPENDS ${FRAG_GLSL}
    COMMENT "Compiling warp.frag -> SPIR-V"
    VERBATIM)

  add_custom_target(${APP_NAME}_shaders DEPENDS ${VERT_SPV} ${FRAG_SPV})
  add_dependencies(${APP_NAME} ${APP_NAME}_shaders)
  target_compile_definitions(${APP_NAME} PRIVATE VK_WARP_SHADERS_DIR="${SHADER_OUT_DIR}")
else()
  message(WARNING "glslangValidator not found. ${APP_NAME} will require precompiled SPIR-V at runtime.")
  target_compile_definitions(${APP_NAME} PRIVATE VK_WARP_SHADERS_DIR="${SHADER_DIR}")
endif()
