#include "pathocore/model/model.hpp"

#include <array>
#include <cstdio>
#include <fstream>
#include <iomanip>
#include <sstream>
#include <stdexcept>

namespace {

std::string jsonEscape(const std::string &value) {
  std::ostringstream out;
  for (const char ch : value) {
    switch (ch) {
    case '"':
      out << "\\\"";
      break;
    case '\\':
      out << "\\\\";
      break;
    case '\n':
      out << "\\n";
      break;
    default:
      out << ch;
      break;
    }
  }
  return out.str();
}

std::uint64_t fnv1a(const std::vector<std::uint8_t> &bytes) {
  std::uint64_t hash = 1469598103934665603ull;
  for (const std::uint8_t byte : bytes) {
    hash ^= byte;
    hash *= 1099511628211ull;
  }
  return hash;
}

} // namespace

namespace pathocore {

std::vector<ModelSpec> modelRegistry() {
  return {
      {.id = "virchow",
       .display_name = "Virchow",
       .provider = "Paige",
       .hf_repo = "paige-ai/Virchow",
       .track = ModelTrack::Product,
       .license_class = ModelLicenseClass::CommercialFriendly,
       .license = "Apache-2.0",
       .default_artifact = "models/virchow/weights/model.onnx",
       .tile_size = 224,
       .embedding_dim = 2560,
       .gated = true,
       .clinical_use_allowed = false},
      {.id = "uni",
       .display_name = "UNI",
       .provider = "Mahmood Lab",
       .hf_repo = "MahmoodLab/UNI",
       .track = ModelTrack::Research,
       .license_class = ModelLicenseClass::ResearchOnly,
       .license = "research/non-commercial terms",
       .default_artifact = "models/uni/weights/model.onnx",
       .tile_size = 224,
       .embedding_dim = 1024,
       .gated = true,
       .clinical_use_allowed = false},
      {.id = "phikon-v2",
       .display_name = "Phikon-v2",
       .provider = "Owkin",
       .hf_repo = "owkin/phikon-v2",
       .track = ModelTrack::Research,
       .license_class = ModelLicenseClass::ResearchOnly,
       .license = "Owkin non-commercial",
       .default_artifact = "models/phikon-v2/weights/model.onnx",
       .tile_size = 224,
       .embedding_dim = 1024,
       .gated = false,
       .clinical_use_allowed = false},
      {.id = "virchow2",
       .display_name = "Virchow2",
       .provider = "Paige",
       .hf_repo = "paige-ai/Virchow2",
       .track = ModelTrack::Research,
       .license_class = ModelLicenseClass::ResearchOnly,
       .license = "CC-BY-NC-ND-4.0",
       .default_artifact = "models/virchow2/weights/model.onnx",
       .tile_size = 224,
       .embedding_dim = 2560,
       .gated = false,
       .clinical_use_allowed = false},
      {.id = "gigapath",
       .display_name = "Prov-GigaPath",
       .provider = "Microsoft / Providence / UW",
       .hf_repo = "prov-gigapath/prov-gigapath",
       .track = ModelTrack::Research,
       .license_class = ModelLicenseClass::Gated,
       .license = "gated research terms",
       .default_artifact = "models/gigapath/weights/model.onnx",
       .tile_size = 256,
       .embedding_dim = 1536,
       .gated = true,
       .clinical_use_allowed = false},
  };
}

std::optional<ModelSpec> findModel(const std::string_view id) {
  for (const ModelSpec &spec : modelRegistry()) {
    if (spec.id == id) {
      return spec;
    }
  }
  return std::nullopt;
}

std::string modelTrackName(const ModelTrack track) {
  switch (track) {
  case ModelTrack::Product:
    return "product";
  case ModelTrack::Research:
    return "research";
  }
  return "unknown";
}

std::string modelLicenseClassName(const ModelLicenseClass license_class) {
  switch (license_class) {
  case ModelLicenseClass::CommercialFriendly:
    return "commercial-friendly";
  case ModelLicenseClass::ResearchOnly:
    return "research-only";
  case ModelLicenseClass::Gated:
    return "gated";
  }
  return "unknown";
}

std::string modelRegistryJson() {
  std::ostringstream out;
  out << "[\n";
  const std::vector<ModelSpec> specs = modelRegistry();
  for (std::size_t i = 0; i < specs.size(); ++i) {
    const ModelSpec &spec = specs[i];
    out << "  {\n";
    out << "    \"id\": \"" << jsonEscape(spec.id) << "\",\n";
    out << "    \"display_name\": \"" << jsonEscape(spec.display_name) << "\",\n";
    out << "    \"provider\": \"" << jsonEscape(spec.provider) << "\",\n";
    out << "    \"hf_repo\": \"" << jsonEscape(spec.hf_repo) << "\",\n";
    out << "    \"track\": \"" << modelTrackName(spec.track) << "\",\n";
    out << "    \"license_class\": \"" << modelLicenseClassName(spec.license_class) << "\",\n";
    out << "    \"license\": \"" << jsonEscape(spec.license) << "\",\n";
    out << "    \"default_artifact\": \"" << jsonEscape(spec.default_artifact) << "\",\n";
    out << "    \"tile_size\": " << spec.tile_size << ",\n";
    out << "    \"embedding_dim\": " << spec.embedding_dim << ",\n";
    out << "    \"gated\": " << (spec.gated ? "true" : "false") << ",\n";
    out << "    \"clinical_use_allowed\": " << (spec.clinical_use_allowed ? "true" : "false")
        << "\n";
    out << "  }" << (i + 1 == specs.size() ? "\n" : ",\n");
  }
  out << "]\n";
  return out.str();
}

std::string sha256File(const std::filesystem::path &path) {
  std::ifstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error("Could not open file for digest: " + path.string());
  }
  std::vector<std::uint8_t> bytes((std::istreambuf_iterator<char>(file)),
                                  std::istreambuf_iterator<char>());
  const std::uint64_t hash = fnv1a(bytes);
  std::ostringstream out;
  out << "fnv1a64:";
  out << std::hex << std::setw(16) << std::setfill('0') << hash;
  return out.str();
}

} // namespace pathocore
