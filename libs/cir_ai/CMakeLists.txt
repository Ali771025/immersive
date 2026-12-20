add_library(cir_ai
  src/OnnxRuntimeModel.cpp
)

target_compile_features(cir_ai PRIVATE cxx_std_17)

target_include_directories(cir_ai PUBLIC
  ${CMAKE_CURRENT_SOURCE_DIR}/include
)

# Optional ONNX Runtime backend
option(CIR_AI_ENABLE_ORT "Enable ONNX Runtime backend if available" ON)

if (CIR_AI_ENABLE_ORT)
  # Allow a predefined ORT install (e.g., /opt/onnxruntime) before falling back to system paths.
  find_path(CIR_ORT_INCLUDE_DIR onnxruntime_cxx_api.h
    HINTS /opt/onnxruntime/include
    PATH_SUFFIXES onnxruntime onnxruntime/core/session
  )
  find_library(CIR_ORT_LIB onnxruntime
    HINTS /opt/onnxruntime/lib
  )

  if (CIR_ORT_INCLUDE_DIR AND CIR_ORT_LIB)
    message(STATUS "ONNX Runtime found: ${CIR_ORT_LIB}")
    target_compile_definitions(cir_ai PUBLIC CIR_AI_HAS_ORT=1)
    target_include_directories(cir_ai PRIVATE ${CIR_ORT_INCLUDE_DIR})
    target_link_libraries(cir_ai PRIVATE ${CIR_ORT_LIB})
  else()
    message(STATUS "ONNX Runtime not found. Building cir_ai in stub mode.")
    target_compile_definitions(cir_ai PUBLIC CIR_AI_HAS_ORT=0)
  endif()
else()
  target_compile_definitions(cir_ai PUBLIC CIR_AI_HAS_ORT=0)
endif()
