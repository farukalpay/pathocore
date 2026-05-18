#include "pathocore/slide/tile_sampler.hpp"

#include <algorithm>
#include <cmath>
#include <stdexcept>

namespace pathocore {

int resolveSamplingLevel(const SlideMetadata &metadata, const TileSamplingOptions &options) {
  if (metadata.levels.empty()) {
    return 0;
  }
  if (options.target_mpp > 0.0) {
    return bestLevelForMpp(metadata, options.target_mpp);
  }
  return std::clamp(options.level, 0, static_cast<int>(metadata.levels.size()) - 1);
}

TileBatch sampleTiles(const SlideMetadata &metadata, const TissueMask &mask,
                      const TileSamplingOptions &options) {
  if (metadata.levels.empty()) {
    throw std::runtime_error("Slide has no readable levels.");
  }
  if (options.tile_size <= 0) {
    throw std::invalid_argument("Tile size must be positive.");
  }

  TileBatch batch;
  batch.options = options;
  batch.mask_level = mask.source_level;
  batch.mask_coverage = mask.coverage;

  const int level = resolveSamplingLevel(metadata, options);
  batch.options.level = level;
  const std::int64_t base_tile = levelToBase(metadata, level, options.tile_size);
  const int stride_px =
      options.stride_px > 0
          ? options.stride_px
          : std::max(1, static_cast<int>(std::llround(static_cast<double>(options.tile_size) *
                                                      (1.0 - std::clamp(options.overlap_fraction, 0.0, 0.95)))));
  const std::int64_t base_stride = std::max<std::int64_t>(1, levelToBase(metadata, level, stride_px));
  const std::int64_t base_width = metadata.levels.front().width;
  const std::int64_t base_height = metadata.levels.front().height;
  if (base_tile <= 0 || base_width <= 0 || base_height <= 0) {
    return batch;
  }

  std::vector<TileCandidate> accepted;
  std::uint64_t id = 0;
  for (std::int64_t y = 0; y + base_tile <= base_height; y += base_stride) {
    for (std::int64_t x = 0; x + base_tile <= base_width; x += base_stride) {
      const double tissue =
          mask.mask.empty() ? 1.0 : mask.coverageInBaseRect(x, y, base_tile, base_tile);
      ++batch.candidate_count;
      if (tissue < options.min_tissue_coverage) {
        continue;
      }
      TileCandidate candidate{.id = id++,
                              .level = level,
                              .x = x,
                              .y = y,
                              .width = options.tile_size,
                              .height = options.tile_size,
                              .base_width = base_tile,
                              .base_height = base_tile,
                              .tissue_coverage = tissue,
                              .cache_key = {.slide_uid = metadata.slide_uid,
                                            .level = level,
                                            .x = x,
                                            .y = y,
                                            .width = options.tile_size,
                                            .height = options.tile_size}};
      accepted.push_back(std::move(candidate));
    }
  }

  std::stable_sort(accepted.begin(), accepted.end(), [](const TileCandidate &lhs,
                                                        const TileCandidate &rhs) {
    if (lhs.tissue_coverage != rhs.tissue_coverage) {
      return lhs.tissue_coverage > rhs.tissue_coverage;
    }
    if (lhs.y != rhs.y) {
      return lhs.y < rhs.y;
    }
    return lhs.x < rhs.x;
  });
  const std::size_t limit =
      options.max_tiles <= 0 ? accepted.size() : std::min<std::size_t>(accepted.size(), options.max_tiles);
  batch.tiles.assign(accepted.begin(), accepted.begin() + static_cast<std::ptrdiff_t>(limit));
  return batch;
}

TileRequest tileRequest(const TileCandidate &candidate) {
  return {.level = candidate.level,
          .x = candidate.x,
          .y = candidate.y,
          .width = candidate.width,
          .height = candidate.height};
}

} // namespace pathocore
