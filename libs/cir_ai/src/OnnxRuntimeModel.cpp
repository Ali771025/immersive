#include <cir/ai/OnnxRuntimeModel.hpp>

#include <sstream>

#if CIR_AI_HAS_ORT
  #include <onnxruntime_cxx_api.h>
#endif

namespace cir::ai {

struct OnnxRuntimeModel::Impl {
#if CIR_AI_HAS_ORT
  Ort::SessionOptions opt;
  std::unique_ptr<Ort::Session> session;
#endif
  std::string path;
};

OnnxRuntimeModel::OnnxRuntimeModel() : m_impl(std::make_unique<Impl>()) {}
OnnxRuntimeModel::~OnnxRuntimeModel() = default;

bool OnnxRuntimeModel::IsAvailable() {
#if CIR_AI_HAS_ORT
  return true;
#else
  return false;
#endif
}

bool OnnxRuntimeModel::Load(const std::string& modelPath, std::string* outError) {
  if (outError) outError->clear();
  m_impl->path = modelPath;

#if !CIR_AI_HAS_ORT
  if (outError) *outError = "ONNX Runtime backend is not available. Rebuild with ONNX Runtime.";
  return false;
#else
  try {
    static Ort::Env env(ORT_LOGGING_LEVEL_WARNING, "cir_ai");
    m_impl->opt.SetIntraOpNumThreads(1);
    m_impl->opt.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_ALL);
    m_impl->session = std::make_unique<Ort::Session>(env, modelPath.c_str(), m_impl->opt);
    return true;
  } catch (const std::exception& e) {
    if (outError) *outError = e.what();
    m_impl->session.reset();
    return false;
  }
#endif
}

bool OnnxRuntimeModel::Run(
  const std::vector<std::pair<std::string, TensorF32>>& inputs,
  const std::vector<std::string>& outputNames,
  std::vector<TensorF32>* outputs,
  std::string* outError
) const {
  if (outError) outError->clear();
  if (!outputs) return false;

#if !CIR_AI_HAS_ORT
  if (outError) *outError = "ONNX Runtime backend is not available.";
  return false;
#else
  if (!m_impl->session) {
    if (outError) *outError = "Model not loaded.";
    return false;
  }
  try {
    Ort::AllocatorWithDefaultOptions allocator;
    Ort::MemoryInfo mem = Ort::MemoryInfo::CreateCpu(OrtArenaAllocator, OrtMemTypeDefault);

    std::vector<const char*> inNames;
    std::vector<Ort::Value> inTensors;
    inNames.reserve(inputs.size());
    inTensors.reserve(inputs.size());

    for (const auto& kv : inputs) {
      inNames.push_back(kv.first.c_str());
      const TensorF32& t = kv.second;
      if (t.shape.empty() || t.data.empty()) {
        throw std::runtime_error("Empty input tensor: " + kv.first);
      }
      Ort::Value v = Ort::Value::CreateTensor<float>(
        mem,
        const_cast<float*>(t.data.data()),
        t.data.size(),
        t.shape.data(),
        t.shape.size()
      );
      inTensors.push_back(std::move(v));
    }

    std::vector<const char*> outNames;
    outNames.reserve(outputNames.size());
    for (const auto& s : outputNames) outNames.push_back(s.c_str());

    auto outVals = m_impl->session->Run(
      Ort::RunOptions{nullptr},
      inNames.data(), inTensors.data(), inTensors.size(),
      outNames.data(), outNames.size()
    );

    outputs->clear();
    outputs->reserve(outVals.size());

    for (auto& ov : outVals) {
      TensorF32 out;
      auto typeInfo = ov.GetTensorTypeAndShapeInfo();
      out.shape = typeInfo.GetShape();
      const size_t n = typeInfo.GetElementCount();
      const float* p = ov.GetTensorData<float>();
      out.data.assign(p, p + n);
      outputs->push_back(std::move(out));
    }

    return true;
  } catch (const std::exception& e) {
    if (outError) *outError = e.what();
    return false;
  }
#endif
}

} // namespace cir::ai
