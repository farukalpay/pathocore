#include "pathocore/slide/tissue.hpp"

#include <algorithm>
#include <array>
#include <cstddef>
#include <cstdint>
#include <cmath>
#include <queue>

namespace pathocore {

bool TissueMask::tissueAt(const int x, const int y) const {
  if (x < 0 || y < 0 || x >= width || y >= height || mask.empty()) {
    return false;
  }
  return mask[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
              static_cast<std::size_t>(x)] != 0u;
}

double TissueMask::coverageInBaseRect(const std::int64_t x, const std::int64_t y,
                                      const std::int64_t rect_width,
                                      const std::int64_t rect_height) const {
  if (rect_width <= 0 || rect_height <= 0 || width <= 0 || height <= 0 || mask.empty()) {
    return 0.0;
  }
  const int x0 = std::clamp(static_cast<int>(std::floor(static_cast<double>(x) / downsample)), 0,
                            width);
  const int y0 = std::clamp(static_cast<int>(std::floor(static_cast<double>(y) / downsample)), 0,
                            height);
  const int x1 = std::clamp(
      static_cast<int>(std::ceil(static_cast<double>(x + rect_width) / downsample)), 0, width);
  const int y1 = std::clamp(
      static_cast<int>(std::ceil(static_cast<double>(y + rect_height) / downsample)), 0, height);
  if (x1 <= x0 || y1 <= y0) {
    return 0.0;
  }
  std::size_t tissue = 0;
  std::size_t total = 0;
  for (int yy = y0; yy < y1; ++yy) {
    for (int xx = x0; xx < x1; ++xx) {
      tissue += tissueAt(xx, yy) ? 1u : 0u;
      ++total;
    }
  }
  return total > 0 ? static_cast<double>(tissue) / static_cast<double>(total) : 0.0;
}

namespace {

std::uint8_t otsuThreshold(const std::array<std::uint32_t, 256> &histogram,
                           const std::uint32_t total) {
  if (total == 0) {
    return 0u;
  }
  double sum = 0.0;
  for (std::size_t i = 0; i < histogram.size(); ++i) {
    sum += static_cast<double>(i) * static_cast<double>(histogram[i]);
  }
  double background_sum = 0.0;
  std::uint32_t background_weight = 0;
  double best_variance = -1.0;
  std::uint8_t threshold = 0u;
  for (std::size_t i = 0; i < histogram.size(); ++i) {
    background_weight += histogram[i];
    if (background_weight == 0) {
      continue;
    }
    const std::uint32_t foreground_weight = total - background_weight;
    if (foreground_weight == 0) {
      break;
    }
    background_sum += static_cast<double>(i) * static_cast<double>(histogram[i]);
    const double background_mean = background_sum / static_cast<double>(background_weight);
    const double foreground_mean = (sum - background_sum) / static_cast<double>(foreground_weight);
    const double variance = static_cast<double>(background_weight) *
                            static_cast<double>(foreground_weight) *
                            (background_mean - foreground_mean) *
                            (background_mean - foreground_mean);
    if (variance > best_variance) {
      best_variance = variance;
      threshold = static_cast<std::uint8_t>(i);
    }
  }
  return threshold;
}

std::vector<std::uint8_t> dilate(const std::vector<std::uint8_t> &mask, const int width,
                                 const int height, const int radius) {
  if (radius <= 0) {
    return mask;
  }
  std::vector<std::uint8_t> out(mask.size(), 0u);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      bool on = false;
      for (int dy = -radius; dy <= radius && !on; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
          const int xx = x + dx;
          const int yy = y + dy;
          if (xx >= 0 && yy >= 0 && xx < width && yy < height &&
              mask[static_cast<std::size_t>(yy) * static_cast<std::size_t>(width) +
                   static_cast<std::size_t>(xx)] != 0u) {
            on = true;
            break;
          }
        }
      }
      if (on) {
        out[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
            static_cast<std::size_t>(x)] = 255u;
      }
    }
  }
  return out;
}

std::vector<std::uint8_t> erode(const std::vector<std::uint8_t> &mask, const int width,
                                const int height, const int radius) {
  if (radius <= 0) {
    return mask;
  }
  std::vector<std::uint8_t> out(mask.size(), 0u);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      bool on = true;
      for (int dy = -radius; dy <= radius && on; ++dy) {
        for (int dx = -radius; dx <= radius; ++dx) {
          const int xx = x + dx;
          const int yy = y + dy;
          if (xx < 0 || yy < 0 || xx >= width || yy >= height ||
              mask[static_cast<std::size_t>(yy) * static_cast<std::size_t>(width) +
                   static_cast<std::size_t>(xx)] == 0u) {
            on = false;
            break;
          }
        }
      }
      if (on) {
        out[static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
            static_cast<std::size_t>(x)] = 255u;
      }
    }
  }
  return out;
}

void removeSmallComponents(TissueMask &mask, const int min_area) {
  if (min_area <= 1 || mask.width <= 0 || mask.height <= 0 || mask.mask.empty()) {
    return;
  }
  std::vector<std::uint8_t> visited(mask.mask.size(), 0u);
  std::vector<std::size_t> component;
  std::queue<std::pair<int, int>> queue;
  const auto index = [&](const int x, const int y) {
    return static_cast<std::size_t>(y) * static_cast<std::size_t>(mask.width) +
           static_cast<std::size_t>(x);
  };
  for (int y = 0; y < mask.height; ++y) {
    for (int x = 0; x < mask.width; ++x) {
      const std::size_t start = index(x, y);
      if (visited[start] != 0u || mask.mask[start] == 0u) {
        continue;
      }
      component.clear();
      visited[start] = 1u;
      queue.push({x, y});
      while (!queue.empty()) {
        const auto [cx, cy] = queue.front();
        queue.pop();
        component.push_back(index(cx, cy));
        constexpr int offsets[4][2] = {{1, 0}, {-1, 0}, {0, 1}, {0, -1}};
        for (const auto &offset : offsets) {
          const int nx = cx + offset[0];
          const int ny = cy + offset[1];
          if (nx < 0 || ny < 0 || nx >= mask.width || ny >= mask.height) {
            continue;
          }
          const std::size_t next = index(nx, ny);
          if (visited[next] != 0u || mask.mask[next] == 0u) {
            continue;
          }
          visited[next] = 1u;
          queue.push({nx, ny});
        }
      }
      if (component.size() < static_cast<std::size_t>(min_area)) {
        for (const std::size_t i : component) {
          mask.mask[i] = 0u;
        }
      }
    }
  }
}

void recomputeCoverage(TissueMask &mask) {
  const std::size_t tissue =
      static_cast<std::size_t>(std::count_if(mask.mask.begin(), mask.mask.end(),
                                             [](std::uint8_t value) { return value != 0u; }));
  mask.coverage =
      mask.mask.empty() ? 0.0 : static_cast<double>(tissue) / static_cast<double>(mask.mask.size());
}

} // namespace

TissueMask detectTissue(const ImageBuffer &image) {
  TissueMask result;
  result.width = image.width;
  result.height = image.height;
  result.source_level = 0;
  result.downsample = 1.0;
  if (image.empty()) {
    return result;
  }
  result.mask.assign(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height),
                     0u);

  std::array<std::uint32_t, 256> saturation_histogram{};
  std::vector<std::uint8_t> saturation_values(
      static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height), 0u);
  std::vector<std::uint8_t> brightness_values(saturation_values.size(), 0u);
  for (int y = 0; y < image.height; ++y) {
    for (int x = 0; x < image.width; ++x) {
      const std::size_t base =
          (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
           static_cast<std::size_t>(x)) *
          4u;
      const float r = static_cast<float>(image.rgba[base + 0u]) / 255.0f;
      const float g = static_cast<float>(image.rgba[base + 1u]) / 255.0f;
      const float b = static_cast<float>(image.rgba[base + 2u]) / 255.0f;
      const float max_channel = std::max({r, g, b});
      const float min_channel = std::min({r, g, b});
      const float saturation = max_channel - min_channel;
      const float brightness = (r + g + b) / 3.0f;
      const std::uint8_t sat = static_cast<std::uint8_t>(std::clamp(saturation, 0.0f, 1.0f) *
                                                         255.0f + 0.5f);
      const std::uint8_t bright = static_cast<std::uint8_t>(
          std::clamp(brightness, 0.0f, 1.0f) * 255.0f + 0.5f);
      const std::size_t pixel =
          static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
          static_cast<std::size_t>(x);
      saturation_values[pixel] = sat;
      brightness_values[pixel] = bright;
      ++saturation_histogram[sat];
    }
  }

  const std::uint8_t otsu = otsuThreshold(saturation_histogram, static_cast<std::uint32_t>(saturation_values.size()));
  const std::uint8_t saturation_threshold = std::max<std::uint8_t>(14u, otsu);
  for (int y = 0; y < image.height; ++y) {
    for (int x = 0; x < image.width; ++x) {
      const std::size_t pixel =
          static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
          static_cast<std::size_t>(x);
      const bool tissue = saturation_values[pixel] >= saturation_threshold &&
                          brightness_values[pixel] < 238u;
      if (tissue) {
        result.mask[pixel] = 255u;
      }
    }
  }

  recomputeCoverage(result);
  return result;
}

TissueMask buildTissueMask(SlideReader &reader, const TissueMaskOptions &options) {
  const SlideMetadata &metadata = reader.metadata();
  if (metadata.levels.empty()) {
    return {};
  }
  int level = static_cast<int>(metadata.levels.size()) - 1;
  for (const SlideLevel &candidate : metadata.levels) {
    if (std::max(candidate.width, candidate.height) <= std::max(1, options.max_side)) {
      level = candidate.level;
      break;
    }
  }
  const SlideLevel &selected = metadata.levels[static_cast<std::size_t>(level)];
  ImageBuffer overview =
      reader.readTile({.level = level,
                       .x = 0,
                       .y = 0,
                       .width = static_cast<int>(std::min<std::int64_t>(selected.width, options.max_side)),
                       .height = static_cast<int>(std::min<std::int64_t>(selected.height, options.max_side))});
  TissueMask mask = detectTissue(overview);
  mask.source_level = level;
  mask.downsample = selected.downsample;
  const int radius = std::max(0, options.morphology_radius);
  mask.mask = erode(dilate(mask.mask, mask.width, mask.height, radius), mask.width, mask.height,
                    radius);
  mask.mask = dilate(erode(mask.mask, mask.width, mask.height, radius), mask.width, mask.height,
                     radius);
  removeSmallComponents(mask, options.min_component_area);
  recomputeCoverage(mask);
  return mask;
}

} // namespace pathocore
