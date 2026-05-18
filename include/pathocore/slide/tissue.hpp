#pragma once

#include "pathocore/core/types.hpp"
#include "pathocore/slide/slide.hpp"

#include <cstdint>
#include <vector>

namespace pathocore {

struct TissueMask {
  int width = 0;
  int height = 0;
  int source_level = 0;
  double downsample = 1.0;
  std::vector<std::uint8_t> mask;
  double coverage = 0.0;

  [[nodiscard]] bool tissueAt(int x, int y) const;
  [[nodiscard]] double coverageInBaseRect(std::int64_t x, std::int64_t y, std::int64_t width,
                                          std::int64_t height) const;
};

struct TissueMaskOptions {
  int max_side = 2048;
  int morphology_radius = 2;
  int min_component_area = 64;
};

[[nodiscard]] TissueMask detectTissue(const ImageBuffer &image);
[[nodiscard]] TissueMask buildTissueMask(SlideReader &reader,
                                         const TissueMaskOptions &options = {});

} // namespace pathocore
