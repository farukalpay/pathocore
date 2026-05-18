#include "pathocore/benchmark/benchmark.hpp"
#include "pathocore/core/profiler.hpp"
#include "pathocore/core/types.hpp"
#include "pathocore/model/model.hpp"
#include "pathocore/model/runtime.hpp"
#include "pathocore/slide/slide.hpp"
#include "pathocore/viewer/viewer.hpp"

#include <cstdlib>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <iostream>
#include <optional>
#include <sstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

namespace {

using namespace pathocore;

struct Args {
  std::vector<std::string> values;

  explicit Args(const int argc, char **argv) {
    values.reserve(static_cast<std::size_t>(argc));
    for (int i = 0; i < argc; ++i) {
      values.emplace_back(argv[i]);
    }
  }

  [[nodiscard]] bool has(const std::string_view flag) const {
    for (const std::string &value : values) {
      if (value == flag) {
        return true;
      }
    }
    return false;
  }

  [[nodiscard]] std::optional<std::string> option(const std::string_view flag) const {
    for (std::size_t i = 0; i + 1u < values.size(); ++i) {
      if (values[i] == flag) {
        return values[i + 1u];
      }
    }
    return std::nullopt;
  }
};

void printHelp() {
  std::cout
      << "PathoCore " << versionString() << "\n\n"
      << "Usage:\n"
      << "  pcore doctor\n"
      << "  pcore scan <slide|demo.pcslide|demo> [--json]\n"
      << "  pcore bench <slide|demo> [--model virchow] [--tiles N] [--tile-size N]\n"
      << "              [--level N] [--target-mpp N] [--stride N] [--overlap N]\n"
      << "              [--min-tissue N] [--tile-cache-mb N] [--prefetch N]\n"
      << "              [--json-out out.json] [--heatmap out.ppm]\n"
      << "  pcore viewer <slide|demo> [--capture out.ppm] [--width N] [--height N] [--smoke-test]\n"
      << "  pcore report [slide] [--out-dir path]\n"
      << "  pcore models list [--json]\n"
      << "  pcore models fetch [model-id|all]\n"
      << "  pcore models verify [model-id|all]\n"
      << "  pcore models export [model-id]\n";
}

int integerOption(const Args &args, const std::string_view name, const int fallback) {
  if (const std::optional<std::string> value = args.option(name); value.has_value()) {
    return std::stoi(*value);
  }
  return fallback;
}

double doubleOption(const Args &args, const std::string_view name, const double fallback) {
  if (const std::optional<std::string> value = args.option(name); value.has_value()) {
    return std::stod(*value);
  }
  return fallback;
}

std::filesystem::path cacheRoot() {
  if (const char *env = std::getenv("PATHOCORE_CACHE"); env != nullptr && *env != '\0') {
    return env;
  }
  return std::filesystem::current_path() / ".pathocore";
}

std::string shellQuote(const std::string &value) {
  std::ostringstream out;
  out << '\'';
  for (const char ch : value) {
    if (ch == '\'') {
      out << "'\\''";
    } else {
      out << ch;
    }
  }
  out << '\'';
  return out.str();
}

int runDoctor() {
  std::cout << "PathoCore " << versionString() << '\n';
  std::cout << "C++ runtime: available\n";
  std::cout << "Rust planner: linked\n";
  std::cout << "OpenSlide: " << (PATHOCORE_HAS_OPENSLIDE ? "available" : "not built") << '\n';
  std::cout << "DICOM WSI: " << (PATHOCORE_HAS_DICOM ? "available" : "not built") << '\n';
  std::cout << "ONNX Runtime: " << (hasOnnxRuntime() ? "available" : "not built") << '\n';
  std::cout << "Cache root: " << cacheRoot() << '\n';
  return 0;
}

int runScan(const Args &args) {
  if (args.values.size() < 3u) {
    throw std::invalid_argument("scan requires a slide path or demo.");
  }
  std::unique_ptr<SlideReader> reader = openSlide(args.values[2]);
  if (args.has("--json")) {
    std::cout << slideMetadataJson(reader->metadata());
    return 0;
  }
  const SlideMetadata &metadata = reader->metadata();
  std::cout << "backend: " << backendName(metadata.backend) << '\n';
  std::cout << "vendor: " << metadata.vendor << '\n';
  std::cout << "levels: " << metadata.levels.size() << '\n';
  for (const SlideLevel &level : metadata.levels) {
    std::cout << "  level " << level.level << ": " << level.width << "x" << level.height
              << " downsample=" << level.downsample << '\n';
  }
  return 0;
}

int runModelList(const Args &args) {
  if (args.has("--json")) {
    std::cout << modelRegistryJson();
    return 0;
  }
  for (const ModelSpec &spec : modelRegistry()) {
    std::cout << spec.id << " | " << spec.display_name << " | " << spec.hf_repo << " | "
              << modelTrackName(spec.track) << " | " << modelLicenseClassName(spec.license_class)
              << '\n';
  }
  return 0;
}

int runModelFetch(const Args &args) {
  const std::string model = args.values.size() >= 4u ? args.values[3] : "all";
  std::ostringstream command;
  command << "python3 scripts/fetch_models.py --model " << model;
  const int code = std::system(command.str().c_str());
  return code == 0 ? 0 : 1;
}

int runModelVerify(const Args &args) {
  const std::string requested = args.values.size() >= 4u ? args.values[3] : "all";
  const std::filesystem::path root = std::filesystem::current_path();
  const std::vector<ModelSpec> specs = modelRegistry();
  bool ok = true;
  for (const ModelSpec &spec : specs) {
    if (requested != "all" && requested != spec.id) {
      continue;
    }
    const std::filesystem::path weights = root / "models" / spec.id / "weights";
    const std::array<std::filesystem::path, 4> candidates = {
        weights / "model.onnx",
        weights / "model.safetensors",
        weights / "pytorch_model.bin",
        weights / "config.json",
    };
    bool found_model = false;
    std::cout << spec.id << " (" << spec.display_name << ")\n";
    for (const std::filesystem::path &candidate : candidates) {
      if (!std::filesystem::exists(candidate)) {
        continue;
      }
      const std::uintmax_t size = std::filesystem::is_regular_file(candidate)
                                      ? std::filesystem::file_size(candidate)
                                      : 0u;
      std::cout << "  ok " << candidate.filename().string() << " " << size << " bytes\n";
      found_model = found_model || candidate.extension() == ".onnx" ||
                    candidate.extension() == ".safetensors" || candidate.extension() == ".bin";
    }
    if (!found_model) {
      ok = false;
      std::cout << "  missing local model artifact under " << weights << '\n';
    }
  }
  if (requested != "all" && !findModel(requested).has_value()) {
    throw std::invalid_argument("Unknown model: " + requested);
  }
  return ok ? 0 : 1;
}

int runModelExport(const Args &args) {
  const std::string model = args.values.size() >= 4u ? args.values[3] : "virchow";
  std::ostringstream command;
  command << "python3 scripts/export_models.py --model " << model;
  const int code = std::system(command.str().c_str());
  return code == 0 ? 0 : 1;
}

int runBench(const Args &args) {
  if (args.values.size() < 3u) {
    throw std::invalid_argument("bench requires a slide path or demo.");
  }
  const std::string model_id = args.option("--model").value_or("virchow");
  const std::optional<ModelSpec> spec = findModel(model_id);
  if (!spec.has_value()) {
    throw std::invalid_argument("Unknown model: " + model_id);
  }
  const int tile_size = integerOption(args, "--tile-size", spec->tile_size);
  const int tiles = integerOption(args, "--tiles", 32);
  const int level = integerOption(args, "--level", 0);
  const double target_mpp = doubleOption(args, "--target-mpp", 0.0);
  const int stride = integerOption(args, "--stride", 0);
  const double overlap = doubleOption(args, "--overlap", 0.0);
  const double min_tissue = doubleOption(args, "--min-tissue", 0.03);
  const int cache_mb = integerOption(args, "--tile-cache-mb", 256);
  const int prefetch = integerOption(args, "--prefetch", 0);
  const int heatmap_width = integerOption(args, "--heatmap-width", 512);
  const int heatmap_height = integerOption(args, "--heatmap-height", 512);

  std::unique_ptr<SlideReader> reader = openSlide(args.values[2]);
  std::unique_ptr<ModelRuntime> runtime = createModelRuntime(*spec, spec->default_artifact);
  BenchmarkOptions options{.model_id = model_id,
                           .tile_size = tile_size,
                           .tiles = tiles,
                           .emit_heatmap = args.option("--heatmap").has_value(),
                           .level = level,
                           .target_mpp = target_mpp,
                           .stride_px = stride,
                           .overlap_fraction = overlap,
                           .min_tissue_coverage = min_tissue,
                           .tile_cache_bytes =
                               static_cast<std::size_t>(std::max(0, cache_mb)) * 1024u * 1024u,
                           .prefetch = static_cast<std::size_t>(std::max(0, prefetch))};
  SlideBenchmark benchmark = runSlideBenchmark(*reader, *runtime, options);
  const std::string json = benchmarkJson(benchmark);

  if (const std::optional<std::string> output = args.option("--json-out"); output.has_value()) {
    const std::filesystem::path path = *output;
    if (path.has_parent_path()) {
      std::filesystem::create_directories(path.parent_path());
    }
    std::ofstream file(path);
    if (!file) {
      throw std::runtime_error("Could not write JSON output: " + path.string());
    }
    file << json;
  }
  if (const std::optional<std::string> output = args.option("--heatmap"); output.has_value()) {
    writeHeatmapPpm(buildHeatmap(benchmark, heatmap_width, heatmap_height), *output);
  }

  std::cout << json;
  return 0;
}

int runViewerCommand(const Args &args) {
  if (args.values.size() < 3u) {
    throw std::invalid_argument("viewer requires a slide path or demo.");
  }
  ViewerOptions options;
  options.width = integerOption(args, "--width", 1280);
  options.height = integerOption(args, "--height", 720);
  options.smoke_test = args.has("--smoke-test");
  if (const std::optional<std::string> capture = args.option("--capture"); capture.has_value()) {
    options.capture_path = *capture;
  }
  return runViewer(args.values[2], options);
}

int runReport(const Args &args) {
  std::filesystem::path slide;
  if (args.values.size() >= 3u && !args.values[2].starts_with("-")) {
    slide = args.values[2];
  }
  const std::filesystem::path out_dir = args.option("--out-dir").value_or("assets/reports/cmu-small-region");
  std::ostringstream command;
  command << "python3 scripts/run_slide_workflow.py";
  if (!slide.empty()) {
    command << " --slide " << shellQuote(slide.string());
  }
  command << " --out-dir " << shellQuote(out_dir.string());
  const int code = std::system(command.str().c_str());
  return code == 0 ? 0 : 1;
}

} // namespace

int main(const int argc, char **argv) {
  try {
    const Args args(argc, argv);
    if (argc < 2 || args.has("--help") || args.has("-h")) {
      printHelp();
      return 0;
    }
    const std::string command = args.values[1];
    if (command == "doctor") {
      return runDoctor();
    }
    if (command == "scan") {
      return runScan(args);
    }
    if (command == "bench") {
      return runBench(args);
    }
    if (command == "viewer") {
      return runViewerCommand(args);
    }
    if (command == "report") {
      return runReport(args);
    }
    if (command == "models") {
      if (args.values.size() < 3u || args.values[2] == "list") {
        return runModelList(args);
      }
      if (args.values[2] == "fetch") {
        return runModelFetch(args);
      }
      if (args.values[2] == "verify") {
        return runModelVerify(args);
      }
      if (args.values[2] == "export") {
        return runModelExport(args);
      }
    }
    printHelp();
    return 1;
  } catch (const std::exception &error) {
    std::cerr << "pcore: " << error.what() << '\n';
    return 1;
  }
}
