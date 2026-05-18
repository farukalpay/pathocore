#include "pathocore/benchmark/benchmark.hpp"

#include <algorithm>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <fstream>
#include <memory>
#include <numeric>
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

std::uint8_t clampByte(const float value) {
  return static_cast<std::uint8_t>(std::clamp(value, 0.0f, 1.0f) * 255.0f + 0.5f);
}

pathocore::Rgba8 heatColor(const float amount) {
  const float t = std::clamp(amount, 0.0f, 1.0f);
  return {clampByte(t), clampByte(0.22f + 0.58f * (1.0f - t)), clampByte(0.35f + 0.45f * (1.0f - t)),
          180u};
}

} // namespace

namespace pathocore {

SlideBenchmark runSlideBenchmark(SlideReader &reader, ModelRuntime &runtime,
                                 const BenchmarkOptions &options) {
  if (reader.metadata().levels.empty()) {
    throw std::runtime_error("Slide has no readable levels.");
  }
  if (options.tiles <= 0 || options.tile_size <= 0) {
    throw std::invalid_argument("Benchmark options must be positive.");
  }

  const auto start = std::chrono::steady_clock::now();
  TileCache cache(options.tile_cache_bytes);
  const TissueMask tissue_mask = buildTissueMask(reader);
  TileSamplingOptions sampling{.tile_size = options.tile_size,
                               .level = options.level,
                               .target_mpp = options.target_mpp,
                               .stride_px = options.stride_px,
                               .overlap_fraction = options.overlap_fraction,
                               .max_tiles = options.tiles,
                               .min_tissue_coverage = options.min_tissue_coverage};
  TileBatch batch = sampleTiles(reader.metadata(), tissue_mask, sampling);
  std::unique_ptr<TilePrefetcher> prefetcher;
  if (options.prefetch > 0) {
    prefetcher = std::make_unique<TilePrefetcher>(reader, cache, options.prefetch);
  }
  std::vector<double> tissue_coverages;
  tissue_coverages.reserve(batch.tiles.size());
  std::vector<float> slide_embedding;
  std::vector<TileObservation> observations;
  observations.reserve(batch.tiles.size());
  std::size_t tiles_read = 0;
  std::size_t tiles_embedded = 0;
  bool used_native_inference = false;

  for (std::size_t index = 0; index < batch.tiles.size(); ++index) {
    const TileCandidate &candidate = batch.tiles[index];
    if (prefetcher) {
      for (std::size_t ahead = 1; ahead <= options.prefetch && index + ahead < batch.tiles.size(); ++ahead) {
        prefetcher->enqueue(tileRequest(batch.tiles[index + ahead]));
      }
    }
    ImageBuffer tile = readCachedTile(reader, cache, tileRequest(candidate));
    ++tiles_read;
    tissue_coverages.push_back(candidate.tissue_coverage);
    TileObservation observation{.x = candidate.x,
                                .y = candidate.y,
                                .width = options.tile_size,
                                .height = options.tile_size,
                                .tissue_coverage = candidate.tissue_coverage,
                                .score = candidate.tissue_coverage,
                                .embedded = false};
    if (candidate.tissue_coverage < options.min_tissue_coverage) {
      observations.push_back(observation);
      continue;
    }
    const EmbeddingResult result = runtime.embedTile(tile);
    if (!result.embedding.empty()) {
      observation.score =
          std::accumulate(result.embedding.begin(), result.embedding.end(), 0.0) /
          static_cast<double>(result.embedding.size());
    }
    observation.embedded = true;
    used_native_inference = used_native_inference || result.used_native_runtime;
    observations.push_back(observation);
    if (slide_embedding.empty()) {
      slide_embedding.assign(result.embedding.size(), 0.0f);
    }
    for (std::size_t i = 0; i < slide_embedding.size() && i < result.embedding.size(); ++i) {
      slide_embedding[i] += result.embedding[i];
    }
    ++tiles_embedded;
  }

  if (tiles_embedded > 0) {
    for (float &value : slide_embedding) {
      value /= static_cast<float>(tiles_embedded);
    }
  }
  if (prefetcher) {
    prefetcher->stop();
  }
  const auto end = std::chrono::steady_clock::now();
  const double elapsed = std::chrono::duration<double>(end - start).count();
  const double mean_tissue = tissue_coverages.empty()
                                 ? 0.0
                                 : std::accumulate(tissue_coverages.begin(), tissue_coverages.end(), 0.0) /
                                       static_cast<double>(tissue_coverages.size());
  const double slide_score = slide_embedding.empty()
                                 ? mean_tissue
                                 : std::accumulate(slide_embedding.begin(), slide_embedding.end(), 0.0) /
                                       static_cast<double>(slide_embedding.size());

  return {.aggregation = {.slide_id = reader.metadata().path.string(),
                          .model_id = runtime.spec().id,
                          .tiles_requested = static_cast<std::size_t>(options.tiles),
                          .tiles_read = tiles_read,
                          .tiles_embedded = tiles_embedded,
                          .mean_tissue_coverage = mean_tissue,
                          .elapsed_seconds = elapsed,
                          .tiles_per_second =
                              elapsed > 0.0 ? static_cast<double>(tiles_read) / elapsed : 0.0,
                          .slide_score = slide_score,
                          .embedding_dim = slide_embedding.size(),
                          .used_native_inference = used_native_inference,
                          .slide_embedding = std::move(slide_embedding),
                          .cache = cache.stats(),
                          .sampling_level = batch.options.level,
                          .tissue_mask_level = batch.mask_level,
                          .tissue_mask_coverage = batch.mask_coverage,
                          .tile_candidates = batch.candidate_count,
                          .stride_px = batch.options.stride_px,
                          .overlap_fraction = batch.options.overlap_fraction,
                          .min_tissue_coverage = batch.options.min_tissue_coverage,
                          .tile_cache_budget_bytes = options.tile_cache_bytes,
                          .prefetch = options.prefetch},
          .observations = std::move(observations)};
}

SlideAggregation aggregateSlide(SlideReader &reader, ModelRuntime &runtime,
                                const BenchmarkOptions &options) {
  return runSlideBenchmark(reader, runtime, options).aggregation;
}

Heatmap buildHeatmap(const SlideBenchmark &benchmark, const int width, const int height) {
  Heatmap heatmap;
  heatmap.width = width;
  heatmap.height = height;
  heatmap.rgba.assign(static_cast<std::size_t>(width) * static_cast<std::size_t>(height) * 4u, 0u);
  if (width <= 0 || height <= 0 || benchmark.observations.empty()) {
    return heatmap;
  }

  std::int64_t max_x = 1;
  std::int64_t max_y = 1;
  for (const TileObservation &observation : benchmark.observations) {
    max_x = std::max<std::int64_t>(max_x, observation.x + observation.width);
    max_y = std::max<std::int64_t>(max_y, observation.y + observation.height);
    heatmap.hotspot_score = std::max(heatmap.hotspot_score, observation.score);
  }

  for (const TileObservation &observation : benchmark.observations) {
    const int x0 = static_cast<int>(std::floor(static_cast<double>(observation.x) /
                                              static_cast<double>(max_x) *
                                              static_cast<double>(width)));
    const int y0 = static_cast<int>(std::floor(static_cast<double>(observation.y) /
                                              static_cast<double>(max_y) *
                                              static_cast<double>(height)));
    const int x1 = std::max(
        x0 + 1, static_cast<int>(std::ceil(static_cast<double>(observation.x + observation.width) /
                                          static_cast<double>(max_x) *
                                          static_cast<double>(width))));
    const int y1 = std::max(
        y0 + 1, static_cast<int>(std::ceil(static_cast<double>(observation.y + observation.height) /
                                          static_cast<double>(max_y) *
                                          static_cast<double>(height))));
    const float amount =
        static_cast<float>(std::clamp(observation.embedded ? observation.score : observation.tissue_coverage,
                                      0.0, 1.0));
    const Rgba8 tint = heatColor(amount);
    for (int y = std::clamp(y0, 0, height); y < std::clamp(y1, 0, height); ++y) {
      for (int x = std::clamp(x0, 0, width); x < std::clamp(x1, 0, width); ++x) {
        const std::size_t base =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
             static_cast<std::size_t>(x)) *
            4u;
        heatmap.rgba[base + 0u] = tint.r;
        heatmap.rgba[base + 1u] = tint.g;
        heatmap.rgba[base + 2u] = tint.b;
        heatmap.rgba[base + 3u] = tint.a;
      }
    }
  }
  return heatmap;
}

std::string aggregationJson(const SlideAggregation &aggregation) {
  std::ostringstream out;
  out << "{\n";
  out << "  \"slide\": \"" << jsonEscape(aggregation.slide_id) << "\",\n";
  out << "  \"model\": \"" << jsonEscape(aggregation.model_id) << "\",\n";
  out << "  \"tiles_requested\": " << aggregation.tiles_requested << ",\n";
  out << "  \"tiles_read\": " << aggregation.tiles_read << ",\n";
  out << "  \"tiles_embedded\": " << aggregation.tiles_embedded << ",\n";
  out << "  \"mean_tissue_coverage\": " << aggregation.mean_tissue_coverage << ",\n";
  out << "  \"elapsed_seconds\": " << aggregation.elapsed_seconds << ",\n";
  out << "  \"tiles_per_second\": " << aggregation.tiles_per_second << ",\n";
  out << "  \"slide_score\": " << aggregation.slide_score << ",\n";
  out << "  \"embedding_dim\": " << aggregation.embedding_dim << ",\n";
  out << "  \"used_native_inference\": " << (aggregation.used_native_inference ? "true" : "false")
      << ",\n";
  out << "  \"sampling_policy\": {\n";
  out << "    \"level\": " << aggregation.sampling_level << ",\n";
  out << "    \"stride_px\": " << aggregation.stride_px << ",\n";
  out << "    \"overlap_fraction\": " << aggregation.overlap_fraction << ",\n";
  out << "    \"min_tissue_coverage\": " << aggregation.min_tissue_coverage << ",\n";
  out << "    \"tile_cache_budget_bytes\": " << aggregation.tile_cache_budget_bytes << ",\n";
  out << "    \"prefetch\": " << aggregation.prefetch << "\n";
  out << "  },\n";
  out << "  \"tissue_mask\": {\n";
  out << "    \"level\": " << aggregation.tissue_mask_level << ",\n";
  out << "    \"coverage\": " << aggregation.tissue_mask_coverage << ",\n";
  out << "    \"candidate_tiles\": " << aggregation.tile_candidates << "\n";
  out << "  },\n";
  out << "  \"cache\": {\n";
  out << "    \"entries\": " << aggregation.cache.entries << ",\n";
  out << "    \"bytes\": " << aggregation.cache.bytes << ",\n";
  out << "    \"hits\": " << aggregation.cache.hits << ",\n";
  out << "    \"misses\": " << aggregation.cache.misses << ",\n";
  out << "    \"evictions\": " << aggregation.cache.evictions << "\n";
  out << "  }\n";
  out << "}\n";
  return out.str();
}

std::string benchmarkJson(const SlideBenchmark &benchmark) {
  std::string json = aggregationJson(benchmark.aggregation);
  const std::size_t insert = json.rfind("\n}");
  if (insert == std::string::npos) {
    return json;
  }

  std::ostringstream observations;
  observations << ",\n";
  observations << "  \"tile_observations\": [";
  for (std::size_t i = 0; i < benchmark.observations.size(); ++i) {
    const TileObservation &observation = benchmark.observations[i];
    observations << (i == 0 ? "\n" : ",\n");
    observations << "    {\"x\": " << observation.x << ", \"y\": " << observation.y
                 << ", \"width\": " << observation.width << ", \"height\": "
                 << observation.height << ", \"tissue_coverage\": "
                 << observation.tissue_coverage << ", \"score\": " << observation.score
                 << ", \"embedded\": " << (observation.embedded ? "true" : "false") << "}";
  }
  if (!benchmark.observations.empty()) {
    observations << '\n';
  }
  observations << "  ]";
  json.insert(insert, observations.str());
  return json;
}

void writeHeatmapPpm(const Heatmap &heatmap, const std::filesystem::path &path) {
  if (heatmap.width <= 0 || heatmap.height <= 0 || heatmap.rgba.empty()) {
    throw std::invalid_argument("Heatmap is empty.");
  }
  if (path.has_parent_path()) {
    std::filesystem::create_directories(path.parent_path());
  }
  std::ofstream file(path, std::ios::binary);
  if (!file) {
    throw std::runtime_error("Could not open heatmap output path.");
  }
  file << "P6\n" << heatmap.width << ' ' << heatmap.height << "\n255\n";
  for (int y = 0; y < heatmap.height; ++y) {
    for (int x = 0; x < heatmap.width; ++x) {
      const std::size_t i =
          (static_cast<std::size_t>(y) * static_cast<std::size_t>(heatmap.width) +
           static_cast<std::size_t>(x)) *
          4u;
      const char rgb[3] = {static_cast<char>(heatmap.rgba[i + 0u]),
                           static_cast<char>(heatmap.rgba[i + 1u]),
                           static_cast<char>(heatmap.rgba[i + 2u])};
      file.write(rgb, sizeof(rgb));
    }
  }
}

} // namespace pathocore
