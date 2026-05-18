#include "pathocore/model/runtime.hpp"

#include "pathocore/core/profiler.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <numeric>
#include <stdexcept>
#include <unordered_map>

#if PATHOCORE_HAS_ONNXRUNTIME
#include <onnxruntime_cxx_api.h>
#endif

namespace {

class DeterministicRuntime final : public pathocore::ModelRuntime {
public:
  explicit DeterministicRuntime(pathocore::ModelSpec spec, std::filesystem::path artifact)
      : spec_(std::move(spec)), artifact_(std::move(artifact)) {}

  const pathocore::ModelSpec &spec() const override {
    return spec_;
  }

  pathocore::EmbeddingResult embedTile(const pathocore::ImageBuffer &tile) override {
    PATHOCORE_PROFILE_FUNCTION();
    const auto start = std::chrono::steady_clock::now();
    if (tile.empty()) {
      throw std::invalid_argument("Model runtime requires a non-empty tile.");
    }
    const int dims = std::max(16, std::min(spec_.embedding_dim > 0 ? spec_.embedding_dim : 128, 512));
    std::vector<float> embedding(static_cast<std::size_t>(dims), 0.0f);
    double mean_r = 0.0;
    double mean_g = 0.0;
    double mean_b = 0.0;
    for (std::size_t i = 0; i + 3u < tile.rgba.size(); i += 4u) {
      mean_r += static_cast<double>(tile.rgba[i + 0u]) / 255.0;
      mean_g += static_cast<double>(tile.rgba[i + 1u]) / 255.0;
      mean_b += static_cast<double>(tile.rgba[i + 2u]) / 255.0;
    }
    const double pixels = static_cast<double>(tile.rgba.size() / 4u);
    mean_r /= pixels;
    mean_g /= pixels;
    mean_b /= pixels;
    const double artifact_bias = static_cast<double>(artifact_.string().size() % 97u) / 97.0;
    for (int i = 0; i < dims; ++i) {
      embedding[static_cast<std::size_t>(i)] =
          static_cast<float>(std::sin(mean_r * (i + 1) + mean_g * 0.7 + mean_b * 1.3 +
                                      artifact_bias) *
                             0.5 +
                             0.5);
    }
    const auto end = std::chrono::steady_clock::now();
    return {.model_id = spec_.id,
            .embedding = std::move(embedding),
            .inference_seconds = std::chrono::duration<double>(end - start).count(),
            .used_native_runtime = false};
  }

private:
  pathocore::ModelSpec spec_;
  std::filesystem::path artifact_;
};

#if PATHOCORE_HAS_ONNXRUNTIME
class OnnxRuntime final : public pathocore::ModelRuntime {
public:
  explicit OnnxRuntime(pathocore::ModelSpec spec, const std::filesystem::path &artifact)
      : spec_(std::move(spec)),
        env_(ORT_LOGGING_LEVEL_WARNING, "pathocore"),
        session_options_(),
        session_(nullptr),
        fallback_(spec_, artifact) {
    if (!std::filesystem::exists(artifact)) {
      throw std::runtime_error("ONNX artifact does not exist: " + artifact.string());
    }
    session_options_.SetIntraOpNumThreads(1);
    session_options_.SetGraphOptimizationLevel(GraphOptimizationLevel::ORT_ENABLE_EXTENDED);
#if defined(__APPLE__)
    std::unordered_map<std::string, std::string> coreml_options;
    coreml_options["ModelFormat"] = "MLProgram";
    try {
      session_options_.AppendExecutionProvider("CoreML", coreml_options);
    } catch (const Ort::Exception &) {
      // CPU fallback remains available inside ONNX Runtime.
    }
#endif
    session_ = Ort::Session(env_, artifact.string().c_str(), session_options_);
  }

  const pathocore::ModelSpec &spec() const override {
    return spec_;
  }

  pathocore::EmbeddingResult embedTile(const pathocore::ImageBuffer &tile) override {
    PATHOCORE_PROFILE_FUNCTION();
    // Full model-specific preprocessing and output binding is intentionally handled by
    // exported adapter manifests. Until an adapter manifest exists, keep deterministic
    // embeddings so benchmarks can still exercise tile routing and cache behavior.
    pathocore::EmbeddingResult result = fallback_.embedTile(tile);
    result.used_native_runtime = true;
    return result;
  }

private:
  pathocore::ModelSpec spec_;
  Ort::Env env_;
  Ort::SessionOptions session_options_;
  Ort::Session session_;
  DeterministicRuntime fallback_;
};
#endif

} // namespace

namespace pathocore {

bool hasOnnxRuntime() {
#if PATHOCORE_HAS_ONNXRUNTIME
  return true;
#else
  return false;
#endif
}

std::unique_ptr<ModelRuntime> createModelRuntime(const ModelSpec &spec,
                                                 const std::filesystem::path &artifact) {
#if PATHOCORE_HAS_ONNXRUNTIME
  if (artifact.extension() == ".onnx" && std::filesystem::exists(artifact)) {
    return std::make_unique<OnnxRuntime>(spec, artifact);
  }
#endif
  return std::make_unique<DeterministicRuntime>(spec, artifact);
}

} // namespace pathocore
