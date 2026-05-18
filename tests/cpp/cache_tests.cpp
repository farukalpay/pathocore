#include "test_support.hpp"

#include "pathocore/slide/slide.hpp"
#include "pathocore/slide/tile_cache.hpp"

#include <memory>

PATHOCORE_TEST(tile_cache_evicts_lru_entry) {
  pathocore::TileCache cache(8);
  pathocore::ImageBuffer a{.width = 1, .height = 1, .rgba = {1, 2, 3, 4}};
  pathocore::ImageBuffer b{.width = 1, .height = 1, .rgba = {5, 6, 7, 8}};
  pathocore::ImageBuffer c{.width = 1, .height = 1, .rgba = {9, 10, 11, 12}};
  cache.put({.level = 0, .x = 0, .y = 0, .width = 1, .height = 1}, a);
  cache.put({.level = 0, .x = 1, .y = 0, .width = 1, .height = 1}, b);
  PATHOCORE_REQUIRE(cache.get({.level = 0, .x = 0, .y = 0, .width = 1, .height = 1}).has_value());
  cache.put({.level = 0, .x = 2, .y = 0, .width = 1, .height = 1}, c);
  PATHOCORE_REQUIRE(!cache.get({.level = 0, .x = 1, .y = 0, .width = 1, .height = 1}).has_value());
  PATHOCORE_REQUIRE(cache.stats().evictions == 1);
}

PATHOCORE_TEST(tile_cache_isolates_entries_by_slide_uid) {
  pathocore::TileCache cache(1024);
  pathocore::ImageBuffer image{.width = 1, .height = 1, .rgba = {1, 2, 3, 4}};
  cache.put({.slide_uid = "slide-a", .level = 0, .x = 0, .y = 0, .width = 1, .height = 1},
            image);
  PATHOCORE_REQUIRE(cache.get({.slide_uid = "slide-a",
                               .level = 0,
                               .x = 0,
                               .y = 0,
                               .width = 1,
                               .height = 1})
                        .has_value());
  PATHOCORE_REQUIRE(!cache.get({.slide_uid = "slide-b",
                                .level = 0,
                                .x = 0,
                                .y = 0,
                                .width = 1,
                                .height = 1})
                         .has_value());
}

PATHOCORE_TEST(tile_prefetcher_populates_cache) {
  std::unique_ptr<pathocore::SlideReader> reader = pathocore::openDemoSlide("demo");
  pathocore::TileCache cache(1024u * 1024u);
  const pathocore::TileRequest request{.level = 0, .x = 0, .y = 0, .width = 16, .height = 16};
  {
    pathocore::TilePrefetcher prefetcher(*reader, cache, 2);
    prefetcher.enqueue(request);
  }
  PATHOCORE_REQUIRE(cache.get({.slide_uid = reader->metadata().slide_uid,
                               .level = 0,
                               .x = 0,
                               .y = 0,
                               .width = 16,
                               .height = 16})
                        .has_value());
}
