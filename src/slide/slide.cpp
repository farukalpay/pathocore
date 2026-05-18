#include "pathocore/slide/slide.hpp"

#include "pathocore/core/profiler.hpp"

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <fstream>
#include <iomanip>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string_view>
#include <limits>

#if PATHOCORE_HAS_OPENSLIDE
#include <openslide/openslide.h>
#endif

#if PATHOCORE_HAS_DICOM
extern "C" {
#include <dicom/dicom.h>
}
#include <openjpeg.h>
#include <turbojpeg.h>
#endif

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
    case '\r':
      out << "\\r";
      break;
    case '\t':
      out << "\\t";
      break;
    default:
      out << ch;
      break;
    }
  }
  return out.str();
}

std::string lowerExtension(const std::filesystem::path &path) {
  std::string ext = path.extension().string();
  std::transform(ext.begin(), ext.end(), ext.begin(),
                 [](unsigned char c) { return static_cast<char>(std::tolower(c)); });
  return ext;
}

std::string stableUidForPath(const std::filesystem::path &path) {
  return path.empty() ? std::string("demo") : std::filesystem::absolute(path).lexically_normal().string();
}

std::unordered_map<std::string, std::string> readKeyValueFile(const std::filesystem::path &path) {
  std::unordered_map<std::string, std::string> values;
  std::ifstream file(path);
  if (!file) {
    return values;
  }
  std::string line;
  while (std::getline(file, line)) {
    if (line.empty() || line[0] == '#') {
      continue;
    }
    const std::size_t split = line.find('=');
    if (split == std::string::npos) {
      continue;
    }
    values.emplace(line.substr(0, split), line.substr(split + 1));
  }
  return values;
}

std::int64_t integerValue(const std::unordered_map<std::string, std::string> &values,
                          const std::string &key, const std::int64_t fallback) {
  const auto found = values.find(key);
  if (found == values.end()) {
    return fallback;
  }
  try {
    return std::stoll(found->second);
  } catch (...) {
    return fallback;
  }
}

double doubleValue(const std::unordered_map<std::string, std::string> &values,
                   const std::string &key, const double fallback) {
  const auto found = values.find(key);
  if (found == values.end()) {
    return fallback;
  }
  try {
    return std::stod(found->second);
  } catch (...) {
    return fallback;
  }
}

class DemoSlideReader final : public pathocore::SlideReader {
public:
  explicit DemoSlideReader(std::filesystem::path path) {
    std::unordered_map<std::string, std::string> values;
    if (!path.empty() && std::filesystem::exists(path)) {
      values = readKeyValueFile(path);
    }

    const std::int64_t base_width = integerValue(values, "width", 8192);
    const std::int64_t base_height = integerValue(values, "height", 6144);
    const int level_count = static_cast<int>(std::clamp(integerValue(values, "levels", 5), 1LL, 12LL));
    metadata_.path = std::move(path);
    metadata_.backend = pathocore::SlideBackend::Demo;
    metadata_.format = "pcslide";
    metadata_.slide_uid = stableUidForPath(metadata_.path);
    metadata_.vendor = "PathoCore demo";
    metadata_.objective_power = values.contains("objective_power") ? values["objective_power"] : "20";
    metadata_.microns_per_pixel_x = doubleValue(values, "mpp_x", 0.5);
    metadata_.microns_per_pixel_y = doubleValue(values, "mpp_y", 0.5);
    metadata_.properties = std::move(values);
    metadata_.levels.reserve(static_cast<std::size_t>(level_count));
    for (int level = 0; level < level_count; ++level) {
      const double downsample = std::pow(2.0, static_cast<double>(level));
      metadata_.levels.push_back({.level = level,
                                  .width = std::max<std::int64_t>(
                                      1, static_cast<std::int64_t>(std::ceil(base_width / downsample))),
                                  .height = std::max<std::int64_t>(
                                      1, static_cast<std::int64_t>(std::ceil(base_height / downsample))),
                                  .downsample = downsample});
    }
  }

  const pathocore::SlideMetadata &metadata() const override {
    return metadata_;
  }

  pathocore::ImageBuffer readTile(const pathocore::TileRequest &request) override {
    PATHOCORE_PROFILE_FUNCTION();
    if (request.width <= 0 || request.height <= 0) {
      throw std::invalid_argument("Tile dimensions must be positive.");
    }
    const int level = std::clamp(request.level, 0, static_cast<int>(metadata_.levels.size()) - 1);
    const pathocore::SlideLevel &slide_level = metadata_.levels[static_cast<std::size_t>(level)];
    pathocore::ImageBuffer image;
    image.width = request.width;
    image.height = request.height;
    image.rgba.resize(static_cast<std::size_t>(image.width) * static_cast<std::size_t>(image.height) *
                      4u);

    for (int y = 0; y < image.height; ++y) {
      for (int x = 0; x < image.width; ++x) {
        const double sx = static_cast<double>(request.x) / std::max<double>(1.0, metadata_.levels.front().width) +
                          (static_cast<double>(x) * slide_level.downsample) /
                              std::max<double>(1.0, metadata_.levels.front().width);
        const double sy = static_cast<double>(request.y) / std::max<double>(1.0, metadata_.levels.front().height) +
                          (static_cast<double>(y) * slide_level.downsample) /
                              std::max<double>(1.0, metadata_.levels.front().height);
        const double ring = std::sin((sx * 31.0 + sy * 17.0) * 3.14159265358979323846);
        const double tissue = std::clamp(0.62 + ring * 0.24 - std::abs(sx - 0.52) * 0.22 -
                                             std::abs(sy - 0.47) * 0.18,
                                         0.0, 1.0);
        const std::uint8_t r = static_cast<std::uint8_t>(238.0 - tissue * 70.0 + sx * 18.0);
        const std::uint8_t g = static_cast<std::uint8_t>(205.0 - tissue * 115.0 + sy * 12.0);
        const std::uint8_t b = static_cast<std::uint8_t>(224.0 - tissue * 52.0 + ring * 12.0);
        const std::size_t base =
            (static_cast<std::size_t>(y) * static_cast<std::size_t>(image.width) +
             static_cast<std::size_t>(x)) *
            4u;
        image.rgba[base + 0u] = r;
        image.rgba[base + 1u] = g;
        image.rgba[base + 2u] = b;
        image.rgba[base + 3u] = 255u;
      }
    }
    return image;
  }

private:
  pathocore::SlideMetadata metadata_;
};

#if PATHOCORE_HAS_OPENSLIDE
class OpenSlideReader final : public pathocore::SlideReader {
public:
  explicit OpenSlideReader(const std::filesystem::path &path) : slide_(openslide_open(path.string().c_str())) {
    if (slide_ == nullptr) {
      throw std::runtime_error("OpenSlide could not open the requested slide.");
    }
    if (const char *error = openslide_get_error(slide_); error != nullptr) {
      throw std::runtime_error(std::string("OpenSlide error: ") + error);
    }

    metadata_.path = path;
    metadata_.backend = pathocore::SlideBackend::OpenSlide;
    metadata_.format = lowerExtension(path).empty() ? "openslide" : lowerExtension(path).substr(1);
    metadata_.slide_uid = stableUidForPath(path);
    if (const char *vendor = openslide_get_property_value(slide_, OPENSLIDE_PROPERTY_NAME_VENDOR);
        vendor != nullptr) {
      metadata_.vendor = vendor;
    }
    if (const char *objective =
            openslide_get_property_value(slide_, OPENSLIDE_PROPERTY_NAME_OBJECTIVE_POWER);
        objective != nullptr) {
      metadata_.objective_power = objective;
    }
    if (const char *mpp_x = openslide_get_property_value(slide_, OPENSLIDE_PROPERTY_NAME_MPP_X);
        mpp_x != nullptr) {
      metadata_.microns_per_pixel_x = std::stod(mpp_x);
    }
    if (const char *mpp_y = openslide_get_property_value(slide_, OPENSLIDE_PROPERTY_NAME_MPP_Y);
        mpp_y != nullptr) {
      metadata_.microns_per_pixel_y = std::stod(mpp_y);
    }

    const int32_t levels = openslide_get_level_count(slide_);
    metadata_.levels.reserve(static_cast<std::size_t>(std::max(levels, int32_t{0})));
    for (int32_t level = 0; level < levels; ++level) {
      int64_t width = 0;
      int64_t height = 0;
      openslide_get_level_dimensions(slide_, level, &width, &height);
      metadata_.levels.push_back({.level = level,
                                  .width = width,
                                  .height = height,
                                  .downsample = openslide_get_level_downsample(slide_, level)});
    }

    if (const char *const *names = openslide_get_property_names(slide_); names != nullptr) {
      for (const char *const *name = names; *name != nullptr; ++name) {
        if (const char *value = openslide_get_property_value(slide_, *name); value != nullptr) {
          metadata_.properties.emplace(*name, value);
        }
      }
    }
  }

  ~OpenSlideReader() override {
    if (slide_ != nullptr) {
      openslide_close(slide_);
    }
  }

  OpenSlideReader(const OpenSlideReader &) = delete;
  OpenSlideReader &operator=(const OpenSlideReader &) = delete;

  const pathocore::SlideMetadata &metadata() const override {
    return metadata_;
  }

  pathocore::ImageBuffer readTile(const pathocore::TileRequest &request) override {
    PATHOCORE_PROFILE_FUNCTION();
    if (request.width <= 0 || request.height <= 0) {
      throw std::invalid_argument("Tile dimensions must be positive.");
    }
    const int level = std::clamp(request.level, 0, static_cast<int>(metadata_.levels.size()) - 1);
    const std::int64_t base_x = std::max<std::int64_t>(0, request.x);
    const std::int64_t base_y = std::max<std::int64_t>(0, request.y);

    std::vector<std::uint32_t> argb(
        static_cast<std::size_t>(request.width) * static_cast<std::size_t>(request.height));
    openslide_read_region(slide_, argb.data(), base_x, base_y, level, request.width, request.height);
    if (const char *error = openslide_get_error(slide_); error != nullptr) {
      throw std::runtime_error(std::string("OpenSlide tile read failed: ") + error);
    }

    pathocore::ImageBuffer image;
    image.width = request.width;
    image.height = request.height;
    image.rgba.resize(argb.size() * 4u);
    for (std::size_t i = 0; i < argb.size(); ++i) {
      const std::uint32_t px = argb[i];
      image.rgba[i * 4u + 0u] = static_cast<std::uint8_t>((px >> 16u) & 0xffu);
      image.rgba[i * 4u + 1u] = static_cast<std::uint8_t>((px >> 8u) & 0xffu);
      image.rgba[i * 4u + 2u] = static_cast<std::uint8_t>(px & 0xffu);
      image.rgba[i * 4u + 3u] = static_cast<std::uint8_t>((px >> 24u) & 0xffu);
    }
    return image;
  }

private:
  openslide_t *slide_ = nullptr;
  pathocore::SlideMetadata metadata_;
};
#endif

#if PATHOCORE_HAS_DICOM
struct DicomErrorHandle {
  DcmError *error = nullptr;

  ~DicomErrorHandle() {
    clear();
  }

  void clear() {
    if (error != nullptr) {
      dcm_error_clear(&error);
    }
  }

  [[nodiscard]] std::string message() const {
    if (error == nullptr) {
      return "unknown DICOM error";
    }
    const char *message = dcm_error_get_message(error);
    const char *summary = dcm_error_get_summary(error);
    if (message != nullptr && *message != '\0') {
      return message;
    }
    return summary != nullptr ? summary : "unknown DICOM error";
  }
};

template <typename T, void (*Destroy)(T *)> struct DicomPtr {
  T *ptr = nullptr;

  DicomPtr() = default;
  explicit DicomPtr(T *value) : ptr(value) {}
  ~DicomPtr() {
    reset(nullptr);
  }
  DicomPtr(const DicomPtr &) = delete;
  DicomPtr &operator=(const DicomPtr &) = delete;
  DicomPtr(DicomPtr &&other) noexcept : ptr(other.ptr) {
    other.ptr = nullptr;
  }
  DicomPtr &operator=(DicomPtr &&other) noexcept {
    if (this != &other) {
      reset(other.ptr);
      other.ptr = nullptr;
    }
    return *this;
  }
  void reset(T *value) {
    if (ptr != nullptr) {
      Destroy(ptr);
    }
    ptr = value;
  }
  [[nodiscard]] T *get() const {
    return ptr;
  }
  [[nodiscard]] explicit operator bool() const {
    return ptr != nullptr;
  }
};

using DicomFilePtr = DicomPtr<DcmFilehandle, dcm_filehandle_destroy>;
using DicomFramePtr = DicomPtr<DcmFrame, dcm_frame_destroy>;
constexpr std::string_view kExplicitVrLittleEndian = "1.2.840.10008.1.2.1";
constexpr std::string_view kJpegBaselineProcess1 = "1.2.840.10008.1.2.4.50";
constexpr std::string_view kJpeg2000Lossless = "1.2.840.10008.1.2.4.90";
constexpr std::string_view kJpeg2000 = "1.2.840.10008.1.2.4.91";
constexpr std::string_view kVlWholeSlideMicroscopy = "1.2.840.10008.5.1.4.1.1.77.1.6";

std::string dicomString(DicomErrorHandle &error, const DcmDataSet *dataset, const char *keyword,
                        const std::string &fallback = {}) {
  error.clear();
  DcmElement *element = dcm_dataset_get(&error.error, dataset, dcm_dict_tag_from_keyword(keyword));
  if (element == nullptr) {
    error.clear();
    return fallback;
  }
  const char *value = nullptr;
  if (!dcm_element_get_value_string(&error.error, element, 0, &value) || value == nullptr) {
    error.clear();
    return fallback;
  }
  return value;
}

std::int64_t dicomInteger(DicomErrorHandle &error, const DcmDataSet *dataset, const char *keyword,
                          const std::int64_t fallback = 0) {
  error.clear();
  DcmElement *element = dcm_dataset_get(&error.error, dataset, dcm_dict_tag_from_keyword(keyword));
  if (element == nullptr) {
    error.clear();
    return fallback;
  }
  int64_t value = fallback;
  if (!dcm_element_get_value_integer(&error.error, element, 0, &value)) {
    error.clear();
    const std::string text = dicomString(error, dataset, keyword);
    if (!text.empty()) {
      try {
        return std::stoll(text);
      } catch (...) {
      }
    }
    return fallback;
  }
  return value;
}

double dicomDecimal(DicomErrorHandle &error, const DcmDataSet *dataset, const char *keyword,
                    const double fallback = 0.0) {
  error.clear();
  DcmElement *element = dcm_dataset_get(&error.error, dataset, dcm_dict_tag_from_keyword(keyword));
  if (element == nullptr) {
    error.clear();
    return fallback;
  }
  double value = fallback;
  if (!dcm_element_get_value_decimal(&error.error, element, 0, &value)) {
    error.clear();
    const std::string text = dicomString(error, dataset, keyword);
    if (!text.empty()) {
      try {
        return std::stod(text);
      } catch (...) {
      }
    }
    return fallback;
  }
  return value;
}

std::vector<double> dicomDecimalList(DicomErrorHandle &error, const DcmDataSet *dataset,
                                     const char *keyword) {
  std::vector<double> values;
  error.clear();
  DcmElement *element = dcm_dataset_get(&error.error, dataset, dcm_dict_tag_from_keyword(keyword));
  if (element == nullptr) {
    error.clear();
    return values;
  }
  const uint32_t count = std::max<uint32_t>(1, dcm_element_get_vm(element));
  for (uint32_t i = 0; i < count; ++i) {
    double value = 0.0;
    if (dcm_element_get_value_decimal(&error.error, element, i, &value)) {
      values.push_back(value);
      continue;
    }
    error.clear();
    const char *text = nullptr;
    if (dcm_element_get_value_string(&error.error, element, i, &text) && text != nullptr) {
      try {
        values.push_back(std::stod(text));
      } catch (...) {
      }
    }
    error.clear();
  }
  return values;
}

bool supportedTransferSyntax(const std::string &uid) {
  return uid == kExplicitVrLittleEndian || uid == kJpegBaselineProcess1 ||
         uid == kJpeg2000Lossless || uid == kJpeg2000;
}

std::vector<std::filesystem::path> dicomFilesForPath(const std::filesystem::path &path) {
  std::vector<std::filesystem::path> files;
  if (std::filesystem::is_regular_file(path)) {
    files.push_back(path);
    return files;
  }
  if (!std::filesystem::is_directory(path)) {
    return files;
  }
  for (const std::filesystem::directory_entry &entry :
       std::filesystem::recursive_directory_iterator(path)) {
    if (!entry.is_regular_file()) {
      continue;
    }
    const std::string ext = lowerExtension(entry.path());
    if (ext == ".dcm" || ext.empty()) {
      files.push_back(entry.path());
    }
  }
  std::sort(files.begin(), files.end());
  return files;
}

pathocore::ImageBuffer blankImage(const int width, const int height) {
  pathocore::ImageBuffer image;
  image.width = width;
  image.height = height;
  image.rgba.assign(static_cast<std::size_t>(std::max(0, width)) *
                        static_cast<std::size_t>(std::max(0, height)) * 4u,
                    255u);
  return image;
}

pathocore::ImageBuffer rgbaFromInterleaved(const char *data, const std::size_t length, const int width,
                                           const int height, const int samples) {
  pathocore::ImageBuffer image = blankImage(width, height);
  const std::size_t pixels = static_cast<std::size_t>(width) * static_cast<std::size_t>(height);
  if (samples == 1) {
    for (std::size_t i = 0; i < pixels && i < length; ++i) {
      const std::uint8_t v = static_cast<std::uint8_t>(data[i]);
      image.rgba[i * 4u + 0u] = v;
      image.rgba[i * 4u + 1u] = v;
      image.rgba[i * 4u + 2u] = v;
    }
    return image;
  }
  const std::size_t needed = pixels * static_cast<std::size_t>(samples);
  for (std::size_t i = 0; i < pixels && i * static_cast<std::size_t>(samples) + 2u < length &&
                          i * static_cast<std::size_t>(samples) + 2u < needed;
       ++i) {
    const std::size_t src = i * static_cast<std::size_t>(samples);
    image.rgba[i * 4u + 0u] = static_cast<std::uint8_t>(data[src + 0u]);
    image.rgba[i * 4u + 1u] = static_cast<std::uint8_t>(data[src + 1u]);
    image.rgba[i * 4u + 2u] = static_cast<std::uint8_t>(data[src + 2u]);
    image.rgba[i * 4u + 3u] = 255u;
  }
  return image;
}

pathocore::ImageBuffer decodeJpeg(const char *data, const std::size_t length) {
  tjhandle handle = tjInitDecompress();
  if (handle == nullptr) {
    throw std::runtime_error("Could not initialize libjpeg-turbo decoder.");
  }
  int width = 0;
  int height = 0;
  int subsamp = 0;
  int colorspace = 0;
  const auto *jpeg = reinterpret_cast<const unsigned char *>(data);
  if (tjDecompressHeader3(handle, jpeg, static_cast<unsigned long>(length), &width, &height,
                          &subsamp, &colorspace) != 0) {
    std::string error = tjGetErrorStr2(handle);
    tjDestroy(handle);
    throw std::runtime_error("JPEG frame decode header failed: " + error);
  }
  pathocore::ImageBuffer image = blankImage(width, height);
  if (tjDecompress2(handle, jpeg, static_cast<unsigned long>(length), image.rgba.data(), 0, 0,
                    height, TJPF_RGBA, TJFLAG_FASTDCT) != 0) {
    std::string error = tjGetErrorStr2(handle);
    tjDestroy(handle);
    throw std::runtime_error("JPEG frame decode failed: " + error);
  }
  tjDestroy(handle);
  return image;
}

struct MemoryStream {
  const std::uint8_t *data = nullptr;
  std::size_t size = 0;
  std::size_t offset = 0;
};

OPJ_SIZE_T openjpegRead(void *buffer, OPJ_SIZE_T bytes, void *user_data) {
  auto *stream = static_cast<MemoryStream *>(user_data);
  const std::size_t remaining = stream->size - std::min(stream->offset, stream->size);
  const std::size_t count = std::min<std::size_t>(remaining, bytes);
  if (count == 0) {
    return static_cast<OPJ_SIZE_T>(-1);
  }
  std::memcpy(buffer, stream->data + stream->offset, count);
  stream->offset += count;
  return count;
}

OPJ_OFF_T openjpegSkip(OPJ_OFF_T bytes, void *user_data) {
  auto *stream = static_cast<MemoryStream *>(user_data);
  const std::size_t skip = static_cast<std::size_t>(std::max<OPJ_OFF_T>(0, bytes));
  stream->offset = std::min(stream->size, stream->offset + skip);
  return static_cast<OPJ_OFF_T>(skip);
}

OPJ_BOOL openjpegSeek(OPJ_OFF_T offset, void *user_data) {
  auto *stream = static_cast<MemoryStream *>(user_data);
  if (offset < 0 || static_cast<std::uint64_t>(offset) > stream->size) {
    return OPJ_FALSE;
  }
  stream->offset = static_cast<std::size_t>(offset);
  return OPJ_TRUE;
}

pathocore::ImageBuffer decodeJpeg2000(const char *data, const std::size_t length) {
  MemoryStream memory{.data = reinterpret_cast<const std::uint8_t *>(data), .size = length};
  opj_stream_t *stream = opj_stream_create(4096, OPJ_TRUE);
  if (stream == nullptr) {
    throw std::runtime_error("Could not create JPEG 2000 stream.");
  }
  opj_stream_set_user_data(stream, &memory, nullptr);
  opj_stream_set_user_data_length(stream, length);
  opj_stream_set_read_function(stream, openjpegRead);
  opj_stream_set_skip_function(stream, openjpegSkip);
  opj_stream_set_seek_function(stream, openjpegSeek);

  const OPJ_CODEC_FORMAT codec_format =
      length >= 12 && std::memcmp(data + 4, "jP  ", 4) == 0 ? OPJ_CODEC_JP2 : OPJ_CODEC_J2K;
  opj_codec_t *codec = opj_create_decompress(codec_format);
  if (codec == nullptr) {
    opj_stream_destroy(stream);
    throw std::runtime_error("Could not create JPEG 2000 decoder.");
  }
  opj_dparameters_t parameters;
  opj_set_default_decoder_parameters(&parameters);
  opj_setup_decoder(codec, &parameters);
  opj_image_t *decoded = nullptr;
  if (!opj_read_header(stream, codec, &decoded) || decoded == nullptr ||
      !opj_decode(codec, stream, decoded) || !opj_end_decompress(codec, stream)) {
    if (decoded != nullptr) {
      opj_image_destroy(decoded);
    }
    opj_destroy_codec(codec);
    opj_stream_destroy(stream);
    throw std::runtime_error("JPEG 2000 frame decode failed.");
  }

  const int width = static_cast<int>(decoded->x1 - decoded->x0);
  const int height = static_cast<int>(decoded->y1 - decoded->y0);
  pathocore::ImageBuffer image = blankImage(width, height);
  const int components = static_cast<int>(decoded->numcomps);
  for (int y = 0; y < height; ++y) {
    for (int x = 0; x < width; ++x) {
      const std::size_t dst = (static_cast<std::size_t>(y) * static_cast<std::size_t>(width) +
                               static_cast<std::size_t>(x)) *
                              4u;
      for (int c = 0; c < std::min(components, 3); ++c) {
        const opj_image_comp_t &component = decoded->comps[c];
        const int cx = std::min<int>(component.w - 1, x);
        const int cy = std::min<int>(component.h - 1, y);
        int value = component.data[static_cast<std::size_t>(cy) * component.w +
                                   static_cast<std::size_t>(cx)];
        if (component.sgnd) {
          value += 1 << (component.prec - 1);
        }
        const int max_value = (1 << std::min<int>(component.prec, 16)) - 1;
        image.rgba[dst + static_cast<std::size_t>(c)] =
            static_cast<std::uint8_t>(std::clamp(value * 255 / std::max(1, max_value), 0, 255));
      }
      if (components == 1) {
        image.rgba[dst + 1u] = image.rgba[dst + 0u];
        image.rgba[dst + 2u] = image.rgba[dst + 0u];
      }
    }
  }
  opj_image_destroy(decoded);
  opj_destroy_codec(codec);
  opj_stream_destroy(stream);
  return image;
}

struct DicomLevel {
  std::filesystem::path path;
  int level = 0;
  std::int64_t width = 0;
  std::int64_t height = 0;
  int tile_width = 0;
  int tile_height = 0;
  int samples = 3;
  int bits_allocated = 8;
  std::string photometric;
  std::string transfer_syntax;
  std::string dimension_organization_type;
};

class DicomSlideReader final : public pathocore::SlideReader {
public:
  explicit DicomSlideReader(const std::filesystem::path &path) {
    const std::vector<std::filesystem::path> files = dicomFilesForPath(path);
    if (files.empty()) {
      throw std::runtime_error("No DICOM files found for requested path.");
    }

    std::string selected_series;
    for (const std::filesystem::path &file : files) {
      DicomErrorHandle error;
      DicomFilePtr handle(dcm_filehandle_create_from_file(&error.error, file.string().c_str()));
      if (!handle) {
        continue;
      }
      const DcmDataSet *metadata = dcm_filehandle_get_metadata_subset(&error.error, handle.get());
      if (metadata == nullptr) {
        continue;
      }
      const std::string sop_class = dicomString(error, metadata, "SOPClassUID");
      if (!sop_class.empty() && sop_class != kVlWholeSlideMicroscopy) {
        continue;
      }
      const std::string series = dicomString(error, metadata, "SeriesInstanceUID");
      if (selected_series.empty()) {
        selected_series = series;
      }
      if (!selected_series.empty() && series != selected_series) {
        continue;
      }
      const std::int64_t width = dicomInteger(error, metadata, "TotalPixelMatrixColumns",
                                              dicomInteger(error, metadata, "Columns", 0));
      const std::int64_t height = dicomInteger(error, metadata, "TotalPixelMatrixRows",
                                               dicomInteger(error, metadata, "Rows", 0));
      if (width <= 0 || height <= 0) {
        continue;
      }
      DicomLevel level;
      level.path = file;
      level.width = width;
      level.height = height;
      level.tile_width = static_cast<int>(dicomInteger(error, metadata, "Columns", 0));
      level.tile_height = static_cast<int>(dicomInteger(error, metadata, "Rows", 0));
      level.samples = static_cast<int>(dicomInteger(error, metadata, "SamplesPerPixel", 3));
      level.bits_allocated = static_cast<int>(dicomInteger(error, metadata, "BitsAllocated", 8));
      level.photometric = dicomString(error, metadata, "PhotometricInterpretation", "RGB");
      level.transfer_syntax = dcm_filehandle_get_transfer_syntax_uid(handle.get()) != nullptr
                                  ? dcm_filehandle_get_transfer_syntax_uid(handle.get())
                                  : dicomString(error, metadata, "TransferSyntaxUID");
      level.dimension_organization_type =
          dicomString(error, metadata, "DimensionOrganizationType", "TILED_FULL");
      if (!supportedTransferSyntax(level.transfer_syntax)) {
        unsupported_transfer_syntaxes_.push_back(level.transfer_syntax);
        continue;
      }
      levels_.push_back(std::move(level));

      if (metadata_.path.empty()) {
        metadata_.path = path;
        metadata_.backend = pathocore::SlideBackend::DicomWsi;
        metadata_.format = "dicom-wsi";
        metadata_.slide_uid = dicomString(error, metadata, "SOPInstanceUID", stableUidForPath(path));
        metadata_.series_instance_uid = series;
        metadata_.transfer_syntax_uid = levels_.back().transfer_syntax;
        metadata_.vendor = dicomString(error, metadata, "Manufacturer");
        metadata_.objective_power = dicomString(error, metadata, "ObjectiveLensPower");
        const std::vector<double> spacing = dicomDecimalList(error, metadata, "PixelSpacing");
        if (spacing.size() >= 2) {
          metadata_.microns_per_pixel_y = spacing[0] * 1000.0;
          metadata_.microns_per_pixel_x = spacing[1] * 1000.0;
        } else {
          metadata_.microns_per_pixel_x =
              dicomDecimal(error, metadata, "ImagedVolumeWidth", 0.0) > 0.0
                  ? dicomDecimal(error, metadata, "ImagedVolumeWidth", 0.0) * 1000.0 /
                        static_cast<double>(width)
                  : 0.0;
          metadata_.microns_per_pixel_y =
              dicomDecimal(error, metadata, "ImagedVolumeHeight", 0.0) > 0.0
                  ? dicomDecimal(error, metadata, "ImagedVolumeHeight", 0.0) * 1000.0 /
                        static_cast<double>(height)
                  : metadata_.microns_per_pixel_x;
        }
        metadata_.properties.emplace("dicom.dimension_organization_type",
                                     levels_.back().dimension_organization_type);
      }
    }

    if (levels_.empty()) {
      std::ostringstream message;
      message << "No supported DICOM WSI levels found.";
      if (!unsupported_transfer_syntaxes_.empty()) {
        message << " Unsupported transfer syntax UID(s): ";
        for (std::size_t i = 0; i < unsupported_transfer_syntaxes_.size(); ++i) {
          message << (i == 0 ? "" : ", ") << unsupported_transfer_syntaxes_[i];
        }
      }
      throw std::runtime_error(message.str());
    }

    std::sort(levels_.begin(), levels_.end(), [](const DicomLevel &lhs, const DicomLevel &rhs) {
      return lhs.width * lhs.height > rhs.width * rhs.height;
    });
    const std::int64_t base_width = levels_.front().width;
    const std::int64_t base_height = levels_.front().height;
    for (std::size_t i = 0; i < levels_.size(); ++i) {
      levels_[i].level = static_cast<int>(i);
      const double downsample_x = static_cast<double>(base_width) / static_cast<double>(levels_[i].width);
      const double downsample_y = static_cast<double>(base_height) / static_cast<double>(levels_[i].height);
      const double downsample = (downsample_x + downsample_y) * 0.5;
      metadata_.levels.push_back({.level = static_cast<int>(i),
                                  .width = levels_[i].width,
                                  .height = levels_[i].height,
                                  .downsample = downsample});
    }
    if (!unsupported_transfer_syntaxes_.empty()) {
      metadata_.warnings.push_back("Some DICOM instances were skipped due to unsupported transfer syntax.");
    }
    metadata_.properties.emplace("dicom.level_count", std::to_string(levels_.size()));
  }

  const pathocore::SlideMetadata &metadata() const override {
    return metadata_;
  }

  pathocore::ImageBuffer readTile(const pathocore::TileRequest &request) override {
    PATHOCORE_PROFILE_FUNCTION();
    if (request.width <= 0 || request.height <= 0) {
      throw std::invalid_argument("Tile dimensions must be positive.");
    }
    const int level_index = std::clamp(request.level, 0, static_cast<int>(levels_.size()) - 1);
    const DicomLevel &level = levels_[static_cast<std::size_t>(level_index)];
    if (level.tile_width <= 0 || level.tile_height <= 0) {
      throw std::runtime_error("DICOM level has invalid frame dimensions.");
    }
    const double downsample = metadata_.levels[static_cast<std::size_t>(level_index)].downsample;
    const std::int64_t level_x = std::max<std::int64_t>(
        0, static_cast<std::int64_t>(std::floor(static_cast<double>(request.x) /
                                                std::max(1.0, downsample))));
    const std::int64_t level_y = std::max<std::int64_t>(
        0, static_cast<std::int64_t>(std::floor(static_cast<double>(request.y) /
                                                std::max(1.0, downsample))));
    const std::int64_t end_x = level_x + request.width;
    const std::int64_t end_y = level_y + request.height;
    const std::int64_t first_column = level_x / level.tile_width;
    const std::int64_t first_row = level_y / level.tile_height;
    const std::int64_t last_column = std::max(first_column, (end_x - 1) / level.tile_width);
    const std::int64_t last_row = std::max(first_row, (end_y - 1) / level.tile_height);

    pathocore::ImageBuffer tile = blankImage(request.width, request.height);
    for (std::int64_t row = first_row; row <= last_row; ++row) {
      for (std::int64_t column = first_column; column <= last_column; ++column) {
        std::optional<pathocore::ImageBuffer> frame =
            readFrame(level, static_cast<std::uint32_t>(column), static_cast<std::uint32_t>(row));
        if (!frame.has_value()) {
          continue;
        }
        const std::int64_t frame_x = column * level.tile_width;
        const std::int64_t frame_y = row * level.tile_height;
        const std::int64_t copy_x0 = std::max<std::int64_t>(level_x, frame_x);
        const std::int64_t copy_y0 = std::max<std::int64_t>(level_y, frame_y);
        const std::int64_t copy_x1 =
            std::min<std::int64_t>(end_x, frame_x + frame->width);
        const std::int64_t copy_y1 =
            std::min<std::int64_t>(end_y, frame_y + frame->height);
        for (std::int64_t sy = copy_y0; sy < copy_y1; ++sy) {
          for (std::int64_t sx = copy_x0; sx < copy_x1; ++sx) {
            const std::size_t src =
                (static_cast<std::size_t>(sy - frame_y) * static_cast<std::size_t>(frame->width) +
                 static_cast<std::size_t>(sx - frame_x)) *
                4u;
            const std::size_t dst =
                (static_cast<std::size_t>(sy - level_y) * static_cast<std::size_t>(tile.width) +
                 static_cast<std::size_t>(sx - level_x)) *
                4u;
            tile.rgba[dst + 0u] = frame->rgba[src + 0u];
            tile.rgba[dst + 1u] = frame->rgba[src + 1u];
            tile.rgba[dst + 2u] = frame->rgba[src + 2u];
            tile.rgba[dst + 3u] = frame->rgba[src + 3u];
          }
        }
      }
    }
    return tile;
  }

private:
  std::optional<pathocore::ImageBuffer> readFrame(const DicomLevel &level,
                                                  const std::uint32_t column,
                                                  const std::uint32_t row) const {
    DicomErrorHandle error;
    DicomFilePtr handle(dcm_filehandle_create_from_file(&error.error, level.path.string().c_str()));
    if (!handle) {
      throw std::runtime_error("Could not open DICOM level: " + error.message());
    }
    DicomFramePtr frame(dcm_filehandle_read_frame_position(&error.error, handle.get(), column, row));
    if (!frame) {
      if (error.error != nullptr && dcm_error_get_code(error.error) == DCM_ERROR_CODE_MISSING_FRAME) {
        error.clear();
        return std::nullopt;
      }
      throw std::runtime_error("Could not read DICOM frame: " + error.message());
    }
    return decodeFrame(frame.get(), level);
  }

  pathocore::ImageBuffer decodeFrame(const DcmFrame *frame, const DicomLevel &level) const {
    const char *data = dcm_frame_get_value(frame);
    const std::size_t length = dcm_frame_get_length(frame);
    if (data == nullptr || length == 0) {
      return blankImage(level.tile_width, level.tile_height);
    }
    const std::string transfer = dcm_frame_get_transfer_syntax_uid(frame) != nullptr
                                     ? dcm_frame_get_transfer_syntax_uid(frame)
                                     : level.transfer_syntax;
    if (transfer == kExplicitVrLittleEndian) {
      if (level.bits_allocated != 8) {
        throw std::runtime_error("DICOM Explicit VR Little Endian frames require 8-bit samples for MVP.");
      }
      return rgbaFromInterleaved(data, length, dcm_frame_get_columns(frame), dcm_frame_get_rows(frame),
                                 dcm_frame_get_samples_per_pixel(frame));
    }
    if (transfer == kJpegBaselineProcess1) {
      return decodeJpeg(data, length);
    }
    if (transfer == kJpeg2000Lossless || transfer == kJpeg2000) {
      return decodeJpeg2000(data, length);
    }
    throw std::runtime_error("Unsupported DICOM transfer syntax: " + transfer);
  }

  pathocore::SlideMetadata metadata_;
  std::vector<DicomLevel> levels_;
  std::vector<std::string> unsupported_transfer_syntaxes_;
};
#endif

} // namespace

namespace pathocore {

std::int64_t SlideMetadata::levelWidth(const int level) const {
  if (level < 0 || level >= static_cast<int>(levels.size())) {
    return 0;
  }
  return levels[static_cast<std::size_t>(level)].width;
}

std::int64_t SlideMetadata::levelHeight(const int level) const {
  if (level < 0 || level >= static_cast<int>(levels.size())) {
    return 0;
  }
  return levels[static_cast<std::size_t>(level)].height;
}

std::unique_ptr<SlideReader> openDemoSlide(const std::filesystem::path &path) {
  return std::make_unique<DemoSlideReader>(path);
}

bool looksLikeDemoSlide(const std::filesystem::path &path) {
  return path.empty() || path == "demo" || path == "demo:" || lowerExtension(path) == ".pcslide";
}

bool looksLikeDicomSlide(const std::filesystem::path &path) {
  if (lowerExtension(path) == ".dcm") {
    return true;
  }
  if (!path.empty() && std::filesystem::is_directory(path)) {
    for (const std::filesystem::directory_entry &entry : std::filesystem::directory_iterator(path)) {
      if (entry.is_regular_file() && lowerExtension(entry.path()) == ".dcm") {
        return true;
      }
    }
  }
  return false;
}

std::unique_ptr<SlideReader> openDicomSlide(const std::filesystem::path &path) {
#if PATHOCORE_HAS_DICOM
  return std::make_unique<DicomSlideReader>(path);
#else
  (void)path;
  throw std::runtime_error(
      "PathoCore was built without direct DICOM WSI support. Install libdicom, libjpeg-turbo, "
      "and OpenJPEG, then rebuild.");
#endif
}

std::unique_ptr<SlideReader> openSlide(const std::filesystem::path &path) {
  if (looksLikeDemoSlide(path)) {
    return openDemoSlide(path);
  }
  if (looksLikeDicomSlide(path)) {
    return openDicomSlide(path);
  }
#if PATHOCORE_HAS_OPENSLIDE
  return std::make_unique<OpenSlideReader>(path);
#else
  throw std::runtime_error(
      "PathoCore was built without OpenSlide. Install OpenSlide or use a .pcslide demo fixture.");
#endif
}

std::string backendName(const SlideBackend backend) {
  switch (backend) {
  case SlideBackend::Demo:
    return "demo";
  case SlideBackend::OpenSlide:
    return "openslide";
  case SlideBackend::DicomWsi:
    return "dicom-wsi";
  }
  return "unknown";
}

std::int64_t levelToBase(const SlideMetadata &metadata, const int level, const std::int64_t value) {
  if (level < 0 || level >= static_cast<int>(metadata.levels.size())) {
    return value;
  }
  return static_cast<std::int64_t>(
      std::llround(static_cast<double>(value) * metadata.levels[static_cast<std::size_t>(level)].downsample));
}

std::int64_t baseToLevel(const SlideMetadata &metadata, const int level, const std::int64_t value) {
  if (level < 0 || level >= static_cast<int>(metadata.levels.size())) {
    return value;
  }
  return static_cast<std::int64_t>(
      std::floor(static_cast<double>(value) / metadata.levels[static_cast<std::size_t>(level)].downsample));
}

int bestLevelForDownsample(const SlideMetadata &metadata, const double downsample) {
  if (metadata.levels.empty()) {
    return 0;
  }
  int best = metadata.levels.front().level;
  double best_distance = std::numeric_limits<double>::max();
  for (const SlideLevel &level : metadata.levels) {
    const double distance = std::abs(std::log2(std::max(1e-9, level.downsample)) -
                                     std::log2(std::max(1e-9, downsample)));
    if (distance < best_distance) {
      best_distance = distance;
      best = level.level;
    }
  }
  return best;
}

int bestLevelForMpp(const SlideMetadata &metadata, const double target_mpp) {
  if (target_mpp <= 0.0 || metadata.microns_per_pixel_x <= 0.0) {
    return 0;
  }
  return bestLevelForDownsample(metadata, target_mpp / metadata.microns_per_pixel_x);
}

std::string slideMetadataJson(const SlideMetadata &metadata) {
  std::ostringstream out;
  out << "{\n";
  out << "  \"path\": \"" << jsonEscape(metadata.path.string()) << "\",\n";
  out << "  \"backend\": \"" << backendName(metadata.backend) << "\",\n";
  out << "  \"format\": \"" << jsonEscape(metadata.format) << "\",\n";
  out << "  \"slide_uid\": \"" << jsonEscape(metadata.slide_uid) << "\",\n";
  out << "  \"series_instance_uid\": \"" << jsonEscape(metadata.series_instance_uid) << "\",\n";
  out << "  \"transfer_syntax_uid\": \"" << jsonEscape(metadata.transfer_syntax_uid) << "\",\n";
  out << "  \"vendor\": \"" << jsonEscape(metadata.vendor) << "\",\n";
  out << "  \"objective_power\": \"" << jsonEscape(metadata.objective_power) << "\",\n";
  out << "  \"microns_per_pixel_x\": " << std::setprecision(8) << metadata.microns_per_pixel_x
      << ",\n";
  out << "  \"microns_per_pixel_y\": " << std::setprecision(8) << metadata.microns_per_pixel_y
      << ",\n";
  out << "  \"levels\": [";
  for (std::size_t i = 0; i < metadata.levels.size(); ++i) {
    const SlideLevel &level = metadata.levels[i];
    out << (i == 0 ? "\n" : ",\n");
    out << "    {\"level\": " << level.level << ", \"width\": " << level.width
        << ", \"height\": " << level.height << ", \"downsample\": " << level.downsample << "}";
  }
  if (!metadata.levels.empty()) {
    out << '\n';
  }
  out << "  ],\n";
  out << "  \"warnings\": [";
  for (std::size_t i = 0; i < metadata.warnings.size(); ++i) {
    out << (i == 0 ? "\n" : ",\n");
    out << "    \"" << jsonEscape(metadata.warnings[i]) << "\"";
  }
  if (!metadata.warnings.empty()) {
    out << '\n';
  }
  out << "  ],\n";
  out << "  \"properties\": {";
  std::size_t emitted = 0;
  for (const auto &[key, value] : metadata.properties) {
    out << (emitted == 0 ? "\n" : ",\n");
    out << "    \"" << jsonEscape(key) << "\": \"" << jsonEscape(value) << "\"";
    ++emitted;
  }
  if (emitted > 0) {
    out << '\n';
  }
  out << "  }\n";
  out << "}\n";
  return out.str();
}

} // namespace pathocore
