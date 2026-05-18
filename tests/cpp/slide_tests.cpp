#include "test_support.hpp"

#include "pathocore/slide/slide.hpp"
#include "pathocore/slide/tile_sampler.hpp"
#include "pathocore/slide/tissue.hpp"

#include <cstdlib>

namespace {

std::filesystem::path fixturePath() {
#ifdef PATHOCORE_TEST_SOURCE_DIR
  return std::filesystem::path(PATHOCORE_TEST_SOURCE_DIR) / "tests" / "fixtures" / "demo.pcslide";
#else
  return "tests/fixtures/demo.pcslide";
#endif
}

void requireOptionalSlide(const char *env_name, pathocore::SlideBackend backend) {
  const char *path = std::getenv(env_name);
  if (path == nullptr || *path == '\0') {
    return;
  }
  std::unique_ptr<pathocore::SlideReader> reader = pathocore::openSlide(path);
  PATHOCORE_REQUIRE(reader->metadata().backend == backend);
  PATHOCORE_REQUIRE(!reader->metadata().levels.empty());
  pathocore::ImageBuffer tile =
      reader->readTile({.level = 0, .x = 0, .y = 0, .width = 32, .height = 32});
  PATHOCORE_REQUIRE(tile.width == 32);
  PATHOCORE_REQUIRE(tile.height == 32);
}

} // namespace

PATHOCORE_TEST(demo_slide_reports_pyramid_levels) {
  std::unique_ptr<pathocore::SlideReader> reader = pathocore::openDemoSlide(fixturePath());
  const pathocore::SlideMetadata &metadata = reader->metadata();
  PATHOCORE_REQUIRE(metadata.backend == pathocore::SlideBackend::Demo);
  PATHOCORE_REQUIRE(metadata.levels.size() == 5);
  PATHOCORE_REQUIRE(metadata.levelWidth(0) == 4096);
}

PATHOCORE_TEST(demo_slide_tile_has_detectable_tissue) {
  std::unique_ptr<pathocore::SlideReader> reader = pathocore::openDemoSlide(fixturePath());
  pathocore::ImageBuffer tile =
      reader->readTile({.level = 0, .x = 512, .y = 512, .width = 128, .height = 128});
  const pathocore::TissueMask mask = pathocore::detectTissue(tile);
  PATHOCORE_REQUIRE(tile.width == 128);
  PATHOCORE_REQUIRE(mask.coverage > 0.01);
}

PATHOCORE_TEST(coordinate_helpers_convert_base_and_level_space) {
  std::unique_ptr<pathocore::SlideReader> reader = pathocore::openDemoSlide(fixturePath());
  const pathocore::SlideMetadata &metadata = reader->metadata();
  PATHOCORE_REQUIRE(pathocore::baseToLevel(metadata, 2, 1024) == 256);
  PATHOCORE_REQUIRE(pathocore::levelToBase(metadata, 2, 256) == 1024);
  PATHOCORE_REQUIRE(pathocore::bestLevelForMpp(metadata, 2.0) == 2);
}

PATHOCORE_TEST(tissue_mask_rejects_blank_and_detects_colored_regions) {
  pathocore::ImageBuffer image;
  image.width = 64;
  image.height = 64;
  image.rgba.assign(64u * 64u * 4u, 255u);
  for (int y = 16; y < 48; ++y) {
    for (int x = 16; x < 48; ++x) {
      const std::size_t i = (static_cast<std::size_t>(y) * 64u + static_cast<std::size_t>(x)) * 4u;
      image.rgba[i + 0u] = 140u;
      image.rgba[i + 1u] = 50u;
      image.rgba[i + 2u] = 120u;
      image.rgba[i + 3u] = 255u;
    }
  }
  const pathocore::TissueMask mask = pathocore::detectTissue(image);
  PATHOCORE_REQUIRE(mask.coverage > 0.20);
  PATHOCORE_REQUIRE(mask.coverage < 0.35);
  PATHOCORE_REQUIRE(mask.tissueAt(32, 32));
  PATHOCORE_REQUIRE(!mask.tissueAt(2, 2));
}

PATHOCORE_TEST(tile_sampler_applies_stride_overlap_and_tissue_threshold) {
  std::unique_ptr<pathocore::SlideReader> reader = pathocore::openDemoSlide(fixturePath());
  pathocore::TissueMask mask;
  mask.width = 64;
  mask.height = 64;
  mask.downsample = 64.0;
  mask.mask.assign(64u * 64u, 0u);
  for (int y = 0; y < 32; ++y) {
    for (int x = 0; x < 32; ++x) {
      mask.mask[static_cast<std::size_t>(y) * 64u + static_cast<std::size_t>(x)] = 255u;
    }
  }
  pathocore::TileSamplingOptions options;
  options.tile_size = 256;
  options.stride_px = 256;
  options.max_tiles = 4;
  options.min_tissue_coverage = 0.10;
  const pathocore::TileBatch batch = pathocore::sampleTiles(reader->metadata(), mask, options);
  PATHOCORE_REQUIRE(batch.candidate_count > 4);
  PATHOCORE_REQUIRE(!batch.tiles.empty());
  PATHOCORE_REQUIRE(batch.tiles.size() <= 4);
  PATHOCORE_REQUIRE(batch.tiles.front().tissue_coverage >= 0.10);
  PATHOCORE_REQUIRE(batch.tiles.front().cache_key.slide_uid == reader->metadata().slide_uid);
}

PATHOCORE_TEST(optional_real_wsi_smoke_paths) {
  requireOptionalSlide("PATHOCORE_TEST_SVS", pathocore::SlideBackend::OpenSlide);
  requireOptionalSlide("PATHOCORE_TEST_NDPI", pathocore::SlideBackend::OpenSlide);
  requireOptionalSlide("PATHOCORE_TEST_MRXS", pathocore::SlideBackend::OpenSlide);
  requireOptionalSlide("PATHOCORE_TEST_DICOM_WSI", pathocore::SlideBackend::DicomWsi);
}
