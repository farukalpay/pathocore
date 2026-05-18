#pragma once

#include "pathocore/core/types.hpp"
#include "pathocore/slide/slide.hpp"

#include <cstddef>
#include <cstdint>
#include <deque>
#include <list>
#include <mutex>
#include <thread>
#include <condition_variable>
#include <optional>
#include <string>
#include <unordered_map>

namespace pathocore {

struct TileKey {
  std::string slide_uid;
  int level = 0;
  std::int64_t x = 0;
  std::int64_t y = 0;
  int width = 0;
  int height = 0;

  [[nodiscard]] std::string toString() const;
};

[[nodiscard]] bool operator==(const TileKey &lhs, const TileKey &rhs);

struct TileCacheStats {
  std::size_t entries = 0;
  std::size_t bytes = 0;
  std::uint64_t hits = 0;
  std::uint64_t misses = 0;
  std::uint64_t evictions = 0;
};

class TileCache {
public:
  explicit TileCache(std::size_t byte_budget = 512u * 1024u * 1024u);

  void clear();
  [[nodiscard]] std::optional<ImageBuffer> get(const TileKey &key);
  void put(TileKey key, ImageBuffer image);
  [[nodiscard]] TileCacheStats stats() const;
  [[nodiscard]] std::size_t byteBudget() const {
    return byte_budget_;
  }

private:
  struct Entry {
    TileKey key;
    ImageBuffer image;
    std::size_t bytes = 0;
  };

  void trim();

  std::size_t byte_budget_ = 0;
  std::size_t bytes_ = 0;
  std::uint64_t hits_ = 0;
  std::uint64_t misses_ = 0;
  std::uint64_t evictions_ = 0;
  mutable std::mutex mutex_;
  std::list<Entry> lru_;
  std::unordered_map<std::string, std::list<Entry>::iterator> entries_;
};

[[nodiscard]] ImageBuffer readCachedTile(SlideReader &reader, TileCache &cache,
                                         const TileRequest &request);

class TilePrefetcher {
public:
  TilePrefetcher(SlideReader &reader, TileCache &cache, std::size_t capacity);
  ~TilePrefetcher();

  TilePrefetcher(const TilePrefetcher &) = delete;
  TilePrefetcher &operator=(const TilePrefetcher &) = delete;

  void enqueue(TileRequest request);
  void stop();

private:
  void run();

  SlideReader &reader_;
  TileCache &cache_;
  std::size_t capacity_ = 0;
  bool stopping_ = false;
  std::mutex mutex_;
  std::condition_variable cv_;
  std::deque<TileRequest> queue_;
  std::thread worker_;
};

} // namespace pathocore
