#pragma once

#include <cstdint>
#include <string>
#include <vector>

namespace pathocore {

struct Vec2 {
  float x = 0.0f;
  float y = 0.0f;
};

struct Vec3 {
  float x = 0.0f;
  float y = 0.0f;
  float z = 0.0f;
};

struct Rgba8 {
  std::uint8_t r = 0;
  std::uint8_t g = 0;
  std::uint8_t b = 0;
  std::uint8_t a = 255;
};

struct ImageBuffer {
  int width = 0;
  int height = 0;
  std::vector<std::uint8_t> rgba;

  [[nodiscard]] bool empty() const noexcept {
    return width <= 0 || height <= 0 || rgba.empty();
  }
};

struct Version {
  int major = 0;
  int minor = 0;
  int patch = 0;
  std::string suffix;
};

[[nodiscard]] Version version();
[[nodiscard]] std::string versionString();

} // namespace pathocore
