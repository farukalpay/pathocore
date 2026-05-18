#pragma once

#include "pathocore/model/model.hpp"

#include <filesystem>
#include <memory>
#include <string>
#include <vector>

namespace pathocore {

struct EmbeddingResult {
  std::string model_id;
  std::vector<float> embedding;
  double inference_seconds = 0.0;
  bool used_native_runtime = false;
};

class ModelRuntime {
public:
  virtual ~ModelRuntime() = default;
  [[nodiscard]] virtual const ModelSpec &spec() const = 0;
  [[nodiscard]] virtual EmbeddingResult embedTile(const ImageBuffer &tile) = 0;
};

[[nodiscard]] std::unique_ptr<ModelRuntime> createModelRuntime(const ModelSpec &spec,
                                                               const std::filesystem::path &artifact);
[[nodiscard]] bool hasOnnxRuntime();

} // namespace pathocore
