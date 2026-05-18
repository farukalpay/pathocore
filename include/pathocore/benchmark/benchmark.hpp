#pragma once

#include "pathocore/core/types.hpp"
#include "pathocore/model/model.hpp"
#include "pathocore/model/runtime.hpp"
#include "pathocore/slide/slide.hpp"
#include "pathocore/slide/tile_cache.hpp"
#include "pathocore/slide/tile_sampler.hpp"
#include "pathocore/slide/tissue.hpp"

#include <filesystem>
#include <string>
#include <cstdint>
#include <vector>

namespace pathocore {

struct SlideAggregation {
  std::string slide_id;
  std::string model_id;
  std::size_t tiles_requested = 0;
  std::size_t tiles_read = 0;
  std::size_t tiles_embedded = 0;
  double mean_tissue_coverage = 0.0;
  double elapsed_seconds = 0.0;
  double tiles_per_second = 0.0;
  double slide_score = 0.0;
  std::size_t embedding_dim = 0;
  bool used_native_inference = false;
  std::vector<float> slide_embedding;
  TileCacheStats cache{};
  int sampling_level = 0;
  int tissue_mask_level = 0;
  double tissue_mask_coverage = 0.0;
  std::size_t tile_candidates = 0;
  int stride_px = 0;
  double overlap_fraction = 0.0;
  double min_tissue_coverage = 0.03;
  std::uint64_t tile_cache_budget_bytes = 0;
  std::size_t prefetch = 0;
};

struct TileObservation {
  std::int64_t x = 0;
  std::int64_t y = 0;
  int width = 0;
  int height = 0;
  double tissue_coverage = 0.0;
  double score = 0.0;
  bool embedded = false;
};

struct SlideBenchmark {
  SlideAggregation aggregation;
  std::vector<TileObservation> observations;
};

struct Heatmap {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;
  double hotspot_score = 0.0;
};

struct BenchmarkOptions {
  std::string model_id = "virchow";
  int tile_size = 224;
  int tiles = 32;
  bool emit_heatmap = false;
  int level = 0;
  double target_mpp = 0.0;
  int stride_px = 0;
  double overlap_fraction = 0.0;
  double min_tissue_coverage = 0.03;
  std::size_t tile_cache_bytes = 256u * 1024u * 1024u;
  std::size_t prefetch = 0;
};

[[nodiscard]] SlideBenchmark runSlideBenchmark(SlideReader &reader, ModelRuntime &runtime,
                                               const BenchmarkOptions &options);
[[nodiscard]] SlideAggregation aggregateSlide(SlideReader &reader, ModelRuntime &runtime,
                                              const BenchmarkOptions &options);
[[nodiscard]] Heatmap buildHeatmap(const SlideBenchmark &benchmark, int width, int height);
[[nodiscard]] std::string aggregationJson(const SlideAggregation &aggregation);
[[nodiscard]] std::string benchmarkJson(const SlideBenchmark &benchmark);
void writeHeatmapPpm(const Heatmap &heatmap, const std::filesystem::path &path);

} // namespace pathocore
