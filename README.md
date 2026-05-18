# PathoCore

PathoCore is a local computational pathology runtime for whole-slide images. It is built for the work that usually gets hidden behind brittle notebooks: open a real SVS/DICOM-style slide, inspect the pyramid, extract tissue-bearing tiles, account for cache and tile work, verify downloaded foundation-model weights, run local embedding benchmarks, and emit a reproducible report with figures.

The first product surface is not autonomous diagnosis. It is a research-use slide workstation and SDK core for pathology labs, CROs, pharma teams, and model researchers who need to answer practical questions:

- Can this machine open my WSI files reliably?
- Where is the tissue, and which tiles were selected?
- Are the model weights actually present and loadable?
- How fast do Virchow and other pathology encoders run locally?
- What report can I hand to a scientist or engineer after one batch run?

## What You Do With It

You use PathoCore when you want a single workstation workflow for slide
inspection, tile routing, model verification, and report generation.

The fastest entry point is:

```bash
./build/pcore report
```

That command downloads the sample slide if needed, scans it, renders an
overview, runs the native slide benchmark, verifies model artifacts, runs local
embedding benchmarks, and writes a report under:

`assets/reports/cmu-small-region/report.md`

If you want the same flow with explicit script control:

```bash
python3 scripts/run_slide_workflow.py \
  --out-dir assets/reports/cmu-small-region \
  --models virchow phikon-v2 \
  --tiles 16 \
  --model-tiles 4 \
  --tile-size 224
```

The report includes slide metadata, an overview render, native tile/cache/tissue
metrics, local model verification, model embedding latency, selected tiles, and
tile-score overlays.

![Workflow overview](assets/reports/cmu-small-region/overview.png)

![Selected WSI tiles](assets/reports/cmu-small-region/selected_tiles.png)

![Model tile scores](assets/reports/cmu-small-region/model_tile_scores.png)

## What Works Now

| Capability | Status |
| --- | --- |
| Real SVS ingest | OpenSlide-backed reader tested on Aperio SVS |
| Tile extraction | Native level-0 tile reads through `SlideReader` |
| Tissue mask | Saturation/brightness tissue filter for tile routing |
| Tile cache | LRU cache with hit/miss/eviction/byte accounting |
| Rust planner | Budgeted tile selection crate with C ABI entrypoint |
| Viewer capture | Software framebuffer overview render to PPM/PNG |
| Heatmap output | Tile observation heatmap from native benchmark pass |
| Model verification | CLI checks local safetensors/bin/config artifacts |
| Real model embeddings | Virchow and Phikon-v2 safetensors benchmarked locally through PyTorch/MPS |
| Native exported-model inference | ONNX Runtime scaffold exists; adapter export is the next hard boundary |

The important line is the last one: `pcore bench` currently uses the native
slide/tile/cache path and a deterministic C++ embedding fallback unless an
exported ONNX artifact exists. Real Virchow and Phikon-v2 model execution is
available today through `scripts/benchmark_models.py`; moving that into the
runtime means exporting and binding adapter manifests.

## Latest Local Results

The current report was generated from `CMU-1-Small-Region.svs`, an Aperio SVS sample read by OpenSlide.

| Field | Value |
| --- | --- |
| Backend | OpenSlide |
| Vendor | Aperio |
| Dimensions | 2220 x 2967 |
| Levels | 1 |

Native runtime pass:

| Metric | Value |
| --- | ---: |
| Tiles requested | 16 |
| Tiles read | 16 |
| Tiles embedded by current C++ fallback | 9 |
| Mean tissue coverage | 0.281118 |
| Elapsed seconds | 0.020711 |
| Tiles / second | 772.56 |
| Cache bytes | 3,211,264 |
| Native exported-model inference used | false |

![Native tile heatmap](assets/reports/cmu-small-region/native_heatmap.png)

Real local model embedding pass:

| Model | Device | Tiles | Artifact | Embedding dim | Seconds / tile | Tiles / second |
| --- | --- | ---: | ---: | ---: | ---: | ---: |
| Virchow | mps | 4 | 2.52 GB | 2560 | 0.1017 | 9.84 |
| Phikon-v2 | mps | 4 | 1.21 GB | 1024 | 0.0372 | 26.90 |

![Model latency](assets/reports/cmu-small-region/model_latency.png)

## Install And Build

```bash
./scripts/bootstrap.sh
```

Manual build:

```bash
cmake -S . -B build -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build build --parallel
ctest --test-dir build --output-on-failure
cargo test --workspace
```

OpenSlide and ONNX Runtime are detected from common Homebrew paths. Without
OpenSlide, only the deterministic `.pcslide` fixture backend is available.

## Model Setup

Virchow is the product-track encoder in this repo. Research adapters include
Phikon-v2, UNI, Virchow2, and Prov-GigaPath metadata.

```bash
HF_TOKEN=... ./build/pcore models fetch virchow
./build/pcore models fetch phikon-v2
./build/pcore models verify virchow
./build/pcore models verify phikon-v2
```

Model files are large and remain gitignored under `models/**/weights/`. The
generated benchmark summaries, figures, and reports are small enough to track.

## CLI

Inspect runtime dependencies:

```bash
./build/pcore doctor
```

Scan a slide:

```bash
./build/pcore scan .pathocore/testdata/CMU-1-Small-Region.svs --json
```

Run the native slide pipeline:

```bash
./build/pcore bench .pathocore/testdata/CMU-1-Small-Region.svs \
  --model virchow \
  --tiles 16 \
  --tile-size 224 \
  --json-out assets/benchmarks/native_svs_benchmark.json \
  --heatmap assets/figures/native_heatmap.ppm
```

Run real local model embedding benchmarks:

```bash
python3 scripts/benchmark_models.py \
  --slide .pathocore/testdata/CMU-1-Small-Region.svs \
  --models virchow phikon-v2 \
  --tiles 4 \
  --tile-size 224 \
  --device auto
```

## Repository Map

| Path | Purpose |
| --- | --- |
| `apps/pcore` | CLI entrypoint for scan, bench, viewer, model management |
| `include/pathocore` | Public C++ headers |
| `src/slide` | OpenSlide ingest, tile cache, tissue detection |
| `src/benchmark` | Slide aggregation, tile observations, heatmap output |
| `src/model` | Model registry and ONNX Runtime session scaffold |
| `src/viewer` | Cross-platform framebuffer overview capture |
| `crates/pathocore-planner` | Rust budgeted tile planner with C ABI |
| `scripts/run_slide_workflow.py` | End-to-end local report workflow |
| `scripts/fetch_sample_slide.py` | Downloads the public sample SVS if missing |
| `scripts/benchmark_models.py` | Real safetensors model benchmark path |
| `assets/reports` | Small tracked example reports and figures |

## Roadmap

1. Export Virchow to ONNX or Core ML with an adapter manifest that captures preprocessing and output binding.
2. Replace the C++ deterministic embedding fallback with native ONNX Runtime execution for exported artifacts.
3. Move the current grid/tissue tile selection onto the Rust planner C ABI in `pcore bench` and expose explicit byte/time budgets.
4. Add CAMELYON16, CAMELYON17, and PANDA manifests with local dataset paths and task metrics.
5. Extend reports from single-slide engineering summaries into batch RUO study reports with cohort-level tables.
