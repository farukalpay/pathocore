#pragma once

#include "pathocore/core/types.hpp"

#include <cstdint>
#include <filesystem>
#include <memory>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

namespace pathocore {

enum class SlideBackend {
  Demo,
  OpenSlide,
  DicomWsi,
};

struct SlideLevel {
  int level = 0;
  std::int64_t width = 0;
  std::int64_t height = 0;
  double downsample = 1.0;
};

struct SlideMetadata {
  std::filesystem::path path;
  SlideBackend backend = SlideBackend::Demo;
  std::string format;
  std::string slide_uid;
  std::string series_instance_uid;
  std::string transfer_syntax_uid;
  std::vector<std::string> warnings;
  std::string vendor;
  std::string objective_power;
  double microns_per_pixel_x = 0.0;
  double microns_per_pixel_y = 0.0;
  std::vector<SlideLevel> levels;
  std::unordered_map<std::string, std::string> properties;

  [[nodiscard]] std::int64_t levelWidth(int level) const;
  [[nodiscard]] std::int64_t levelHeight(int level) const;
};

struct TileRequest {
  int level = 0;
  // x/y are always level-0/base-space origins. width/height are output pixels
  // at the requested level.
  std::int64_t x = 0;
  std::int64_t y = 0;
  int width = 256;
  int height = 256;
};

class SlideReader {
public:
  virtual ~SlideReader() = default;
  [[nodiscard]] virtual const SlideMetadata &metadata() const = 0;
  [[nodiscard]] virtual ImageBuffer readTile(const TileRequest &request) = 0;
};

[[nodiscard]] std::unique_ptr<SlideReader> openSlide(const std::filesystem::path &path);
[[nodiscard]] std::unique_ptr<SlideReader> openDemoSlide(const std::filesystem::path &path);
[[nodiscard]] std::unique_ptr<SlideReader> openDicomSlide(const std::filesystem::path &path);
[[nodiscard]] bool looksLikeDemoSlide(const std::filesystem::path &path);
[[nodiscard]] bool looksLikeDicomSlide(const std::filesystem::path &path);
[[nodiscard]] std::string backendName(SlideBackend backend);
[[nodiscard]] std::string slideMetadataJson(const SlideMetadata &metadata);
[[nodiscard]] std::int64_t levelToBase(const SlideMetadata &metadata, int level,
                                       std::int64_t value);
[[nodiscard]] std::int64_t baseToLevel(const SlideMetadata &metadata, int level,
                                       std::int64_t value);
[[nodiscard]] int bestLevelForDownsample(const SlideMetadata &metadata, double downsample);
[[nodiscard]] int bestLevelForMpp(const SlideMetadata &metadata, double target_mpp);

} // namespace pathocore
