#pragma once

#include "pathocore/core/framebuffer.hpp"
#include "pathocore/slide/slide.hpp"

#include <filesystem>

namespace pathocore {

struct ViewerOptions {
  int width = 1280;
  int height = 720;
  int max_frames = 0;
  bool smoke_test = false;
  std::filesystem::path capture_path;
};

int runViewer(const std::filesystem::path &slide_path, const ViewerOptions &options);
void renderSlideOverview(SlideReader &reader, SoftwareFrameBuffer &framebuffer, int width,
                         int height);

} // namespace pathocore
