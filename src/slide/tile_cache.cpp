#include "pathocore/slide/tile_cache.hpp"

#include <exception>
#include <sstream>
#include <utility>

namespace pathocore {

std::string TileKey::toString() const {
  std::ostringstream out;
  out << slide_uid << ':' << level << ':' << x << ':' << y << ':' << width << ':' << height;
  return out.str();
}

bool operator==(const TileKey &lhs, const TileKey &rhs) {
  return lhs.slide_uid == rhs.slide_uid && lhs.level == rhs.level && lhs.x == rhs.x && lhs.y == rhs.y &&
         lhs.width == rhs.width && lhs.height == rhs.height;
}

TileCache::TileCache(const std::size_t byte_budget) : byte_budget_(byte_budget) {}

void TileCache::clear() {
  std::lock_guard<std::mutex> lock(mutex_);
  bytes_ = 0;
  lru_.clear();
  entries_.clear();
}

std::optional<ImageBuffer> TileCache::get(const TileKey &key) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::string id = key.toString();
  const auto found = entries_.find(id);
  if (found == entries_.end()) {
    ++misses_;
    return std::nullopt;
  }
  ++hits_;
  lru_.splice(lru_.begin(), lru_, found->second);
  return found->second->image;
}

void TileCache::put(TileKey key, ImageBuffer image) {
  std::lock_guard<std::mutex> lock(mutex_);
  const std::string id = key.toString();
  const std::size_t bytes = image.rgba.size();
  if (const auto found = entries_.find(id); found != entries_.end()) {
    bytes_ -= found->second->bytes;
    lru_.erase(found->second);
    entries_.erase(found);
  }

  lru_.push_front(Entry{.key = std::move(key), .image = std::move(image), .bytes = bytes});
  entries_[id] = lru_.begin();
  bytes_ += bytes;
  trim();
}

TileCacheStats TileCache::stats() const {
  std::lock_guard<std::mutex> lock(mutex_);
  return {.entries = entries_.size(),
          .bytes = bytes_,
          .hits = hits_,
          .misses = misses_,
          .evictions = evictions_};
}

void TileCache::trim() {
  while (byte_budget_ > 0 && bytes_ > byte_budget_ && !lru_.empty()) {
    Entry &entry = lru_.back();
    bytes_ -= entry.bytes;
    entries_.erase(entry.key.toString());
    lru_.pop_back();
    ++evictions_;
  }
}

ImageBuffer readCachedTile(SlideReader &reader, TileCache &cache, const TileRequest &request) {
  const TileKey key{.slide_uid = reader.metadata().slide_uid,
                    .level = request.level,
                    .x = request.x,
                    .y = request.y,
                    .width = request.width,
                    .height = request.height};
  if (std::optional<ImageBuffer> cached = cache.get(key); cached.has_value()) {
    return *cached;
  }
  ImageBuffer image = reader.readTile(request);
  cache.put(key, image);
  return image;
}

TilePrefetcher::TilePrefetcher(SlideReader &reader, TileCache &cache, const std::size_t capacity)
    : reader_(reader), cache_(cache), capacity_(capacity) {
  if (capacity_ > 0) {
    worker_ = std::thread([this] { run(); });
  }
}

TilePrefetcher::~TilePrefetcher() {
  stop();
}

void TilePrefetcher::enqueue(TileRequest request) {
  if (capacity_ == 0) {
    return;
  }
  {
    std::lock_guard<std::mutex> lock(mutex_);
    if (stopping_) {
      return;
    }
    const TileKey key{.slide_uid = reader_.metadata().slide_uid,
                      .level = request.level,
                      .x = request.x,
                      .y = request.y,
                      .width = request.width,
                      .height = request.height};
    if (cache_.get(key).has_value()) {
      return;
    }
    while (queue_.size() >= capacity_) {
      queue_.pop_front();
    }
    queue_.push_back(request);
  }
  cv_.notify_one();
}

void TilePrefetcher::stop() {
  {
    std::lock_guard<std::mutex> lock(mutex_);
    stopping_ = true;
  }
  cv_.notify_all();
  if (worker_.joinable()) {
    worker_.join();
  }
}

void TilePrefetcher::run() {
  while (true) {
    TileRequest request;
    {
      std::unique_lock<std::mutex> lock(mutex_);
      cv_.wait(lock, [this] { return stopping_ || !queue_.empty(); });
      if (stopping_ && queue_.empty()) {
        return;
      }
      request = queue_.front();
      queue_.pop_front();
    }
    try {
      (void)readCachedTile(reader_, cache_, request);
    } catch (const std::exception &) {
      // Prefetch is opportunistic; foreground reads will surface failures.
    }
  }
}

} // namespace pathocore
