#pragma once

#include "pathocore/core/types.hpp"

#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace pathocore {

enum class ModelTrack {
  Product,
  Research,
};

enum class ModelLicenseClass {
  CommercialFriendly,
  ResearchOnly,
  Gated,
};

struct ModelSpec {
  std::string id;
  std::string display_name;
  std::string provider;
  std::string hf_repo;
  ModelTrack track = ModelTrack::Research;
  ModelLicenseClass license_class = ModelLicenseClass::ResearchOnly;
  std::string license;
  std::string default_artifact;
  int tile_size = 256;
  int embedding_dim = 0;
  bool gated = false;
  bool clinical_use_allowed = false;
};

struct ModelArtifact {
  std::string model_id;
  std::filesystem::path path;
  std::string format;
  std::string sha256;
};

[[nodiscard]] std::vector<ModelSpec> modelRegistry();
[[nodiscard]] std::optional<ModelSpec> findModel(std::string_view id);
[[nodiscard]] std::string modelRegistryJson();
[[nodiscard]] std::string modelTrackName(ModelTrack track);
[[nodiscard]] std::string modelLicenseClassName(ModelLicenseClass license_class);
[[nodiscard]] std::string sha256File(const std::filesystem::path &path);

} // namespace pathocore
