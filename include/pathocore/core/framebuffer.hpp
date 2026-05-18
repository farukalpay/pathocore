// Author: Faruk Alpay
// Do not remove this notice.

#pragma once

#include "pathocore/core/types.hpp"

#include <cstdint>
#include <filesystem>
#include <span>
#include <vector>

namespace pathocore {

struct FrameVertex {
  float x = 0.0f;
  float y = 0.0f;
  float depth = 1.0f;
  Rgba8 color{};
};

class SoftwareFrameBuffer {
public:
  void resize(int width, int height);
  void clear(Vec3 color);
  void clearTransparent();
  void replaceRgba8(int width, int height, std::span<const std::uint8_t> pixels);
  void fillRect(float x, float y, float width, float height, Rgba8 color);
  void drawTriangle(FrameVertex a, FrameVertex b, FrameVertex c, bool alpha_blend = true);
  void writePpm(const std::filesystem::path &path, int expected_width = 0,
                int expected_height = 0) const;

  [[nodiscard]] int width() const noexcept {
    return width_;
  }

  [[nodiscard]] int height() const noexcept {
    return height_;
  }

  [[nodiscard]] bool empty() const noexcept {
    return width_ <= 0 || height_ <= 0 || rgba_.empty();
  }

  [[nodiscard]] std::span<const std::uint8_t> rgba8() const noexcept {
    return rgba_;
  }

private:
  void putPixel(int x, int y, float depth, Rgba8 color, bool alpha_blend);

  int width_ = 0;
  int height_ = 0;
  std::vector<std::uint8_t> rgba_{};
  std::vector<float> depth_{};
};

[[nodiscard]] SoftwareFrameBuffer &activeFrameBuffer();
[[nodiscard]] Rgba8 rgba(Vec3 color, float alpha = 1.0f);

} // namespace pathocore
