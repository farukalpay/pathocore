#pragma once

#include "pathocore/slide/slide.hpp"
#include "pathocore/slide/tile_cache.hpp"
#include "pathocore/slide/tissue.hpp"

#include <cstdint>
#include <optional>
#include <vector>

namespace pathocore {

enum class TileEdgePolicy {
  DropPartial,
};

struct TileSamplingOptions {
  int tile_size = 224;
  int level = 0;
  double target_mpp = 0.0;
  int stride_px = 0;
  double overlap_fraction = 0.0;
  int max_tiles = 32;
  double min_tissue_coverage = 0.03;
  TileEdgePolicy edge_policy = TileEdgePolicy::DropPartial;
};

struct TileCandidate {
  std::uint64_t id = 0;
  int level = 0;
  std::int64_t x = 0;
  std::int64_t y = 0;
  int width = 0;
  int height = 0;
  std::int64_t base_width = 0;
  std::int64_t base_height = 0;
  double tissue_coverage = 0.0;
  TileKey cache_key;
};

struct TileBatch {
  TileSamplingOptions options;
  int mask_level = 0;
  double mask_coverage = 0.0;
  std::size_t candidate_count = 0;
  std::vector<TileCandidate> tiles;
};

[[nodiscard]] int resolveSamplingLevel(const SlideMetadata &metadata,
                                       const TileSamplingOptions &options);
[[nodiscard]] TileBatch sampleTiles(const SlideMetadata &metadata, const TissueMask &mask,
                                    const TileSamplingOptions &options);
[[nodiscard]] TileRequest tileRequest(const TileCandidate &candidate);

} // namespace pathocore
