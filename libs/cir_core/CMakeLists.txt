add_library(cir_core STATIC
  src/ProjectIO.cpp
  src/MeshIO.cpp
  src/MeshGenerator.cpp
  src/Log.cpp
)

target_include_directories(cir_core PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# find_package(nlohmann_json 3.2.0 QUIET)
# if (NOT nlohmann_json_FOUND)
#   include(FetchContent)
#   FetchContent_Declare(
#     nlohmann_json
#     GIT_REPOSITORY https://github.com/nlohmann/json.git
#     GIT_TAG v3.11.2
#   )
#   FetchContent_MakeAvailable(nlohmann_json)
# endif()
# target_link_libraries(cir_core PUBLIC nlohmann_json::nlohmann_json)
