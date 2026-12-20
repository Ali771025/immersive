#pragma once
#include <cstdint>
#include <memory>
#include <string>
#include <utility>
#include <vector>

namespace cir::ai {

struct TensorF32 {
  std::vector<int64_t> shape; // e.g. {1, C, H, W}
  std::vector<float> data;
};

class OnnxRuntimeModel {
public:
  OnnxRuntimeModel();
  ~OnnxRuntimeModel();

  OnnxRuntimeModel(const OnnxRuntimeModel&) = delete;
  OnnxRuntimeModel& operator=(const OnnxRuntimeModel&) = delete;

  static bool IsAvailable();

  bool Load(const std::string& modelPath, std::string* outError = nullptr);

  // Runs inference with named float32 tensors.
  // outputNames controls which outputs to fetch.
  bool Run(
    const std::vector<std::pair<std::string, TensorF32>>& inputs,
    const std::vector<std::string>& outputNames,
    std::vector<TensorF32>* outputs,
    std::string* outError = nullptr
  ) const;

private:
  struct Impl;
  std::unique_ptr<Impl> m_impl;
};

} // namespace cir::ai
