#include "pathocore/viewer/viewer.hpp"

#include "pathocore/slide/tissue.hpp"

#include <algorithm>
#include <cmath>
#include <iostream>
#include <stdexcept>

namespace {

pathocore::Rgba8 heatColor(const double amount) {
  const float t = static_cast<float>(std::clamp(amount, 0.0, 1.0));
  return pathocore::Rgba8{static_cast<std::uint8_t>(255.0f * t),
                          static_cast<std::uint8_t>(80.0f + 120.0f * (1.0f - t)),
                          static_cast<std::uint8_t>(120.0f + 70.0f * (1.0f - t)), 96u};
}

} // namespace

namespace pathocore {

void renderSlideOverview(SlideReader &reader, SoftwareFrameBuffer &framebuffer, const int width,
                         const int height) {
  if (width <= 0 || height <= 0) {
    throw std::invalid_argument("Viewer dimensions must be positive.");
  }
  framebuffer.resize(width, height);
  framebuffer.clear({0.075f, 0.083f, 0.095f});

  const SlideMetadata &metadata = reader.metadata();
  if (metadata.levels.empty()) {
    return;
  }
  const int level = static_cast<int>(metadata.levels.size()) - 1;
  const SlideLevel &overview = metadata.levels.back();
  const int tile_w = std::clamp(width - 96, 128, width);
  const int tile_h = std::clamp(height - 96, 128, height);
  ImageBuffer image = reader.readTile({.level = level,
                                       .x = 0,
                                       .y = 0,
                                       .width = static_cast<int>(overview.width),
                                       .height = static_cast<int>(overview.height)});

  const float scale =
      std::min(static_cast<float>(tile_w) / static_cast<float>(std::max(1, image.width)),
               static_cast<float>(tile_h) / static_cast<float>(std::max(1, image.height)));
  const int draw_w = std::max(1, static_cast<int>(static_cast<float>(image.width) * scale));
  const int draw_h = std::max(1, static_cast<int>(static_cast<float>(image.height) * scale));
  const int origin_x = (width - draw_w) / 2;
  const int origin_y = (height - draw_h) / 2;

  for (int y = 0; y < draw_h; ++y) {
    const int sy = std::min(image.height - 1, static_cast<int>(static_cast<float>(y) / scale));
    for (int x = 0; x < draw_w; ++x) {
      const int sx = std::min(image.width - 1, static_cast<int>(static_cast<float>(x) / scale));
      const std::size_t src =
          (static_cast<std::size_t>(sy) * static_cast<std::size_t>(image.width) +
           static_cast<std::size_t>(sx)) *
          4u;
      framebuffer.fillRect(static_cast<float>(origin_x + x), static_cast<float>(origin_y + y), 1.0f,
                           1.0f,
                           Rgba8{image.rgba[src + 0u], image.rgba[src + 1u], image.rgba[src + 2u],
                                 255u});
    }
  }

  const TissueMask mask = detectTissue(image);
  const Rgba8 overlay = heatColor(mask.coverage);
  framebuffer.fillRect(static_cast<float>(origin_x), static_cast<float>(origin_y),
                       static_cast<float>(draw_w), 8.0f, overlay);
  framebuffer.fillRect(static_cast<float>(origin_x), static_cast<float>(origin_y + draw_h - 8),
                       static_cast<float>(draw_w), 8.0f, overlay);
  framebuffer.fillRect(static_cast<float>(origin_x), static_cast<float>(origin_y), 8.0f,
                       static_cast<float>(draw_h), overlay);
  framebuffer.fillRect(static_cast<float>(origin_x + draw_w - 8), static_cast<float>(origin_y),
                       8.0f, static_cast<float>(draw_h), overlay);
}

int runViewer(const std::filesystem::path &slide_path, const ViewerOptions &options) {
  std::unique_ptr<SlideReader> reader = openSlide(slide_path);
  SoftwareFrameBuffer &framebuffer = activeFrameBuffer();
  renderSlideOverview(*reader, framebuffer, options.width, options.height);

  if (!options.capture_path.empty()) {
    framebuffer.writePpm(options.capture_path, options.width, options.height);
  }

  if (!options.smoke_test && options.capture_path.empty()) {
    const std::filesystem::path fallback =
        std::filesystem::current_path() / "build" / "pathocore_viewer.ppm";
    framebuffer.writePpm(fallback, options.width, options.height);
    std::cout << "Viewer rendered a cross-platform framebuffer preview: " << fallback << '\n';
    std::cout << "Interactive platform windows are intentionally isolated behind this viewer "
                 "contract for the next layer.\n";
  }
  return 0;
}

} // namespace pathocore
