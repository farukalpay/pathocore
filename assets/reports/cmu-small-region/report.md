# PathoCore Slide Workflow Report

This report is generated from one local WSI workflow: scan the slide, render an
overview, run native tile/tissue/cache aggregation, verify downloaded model
weights, and benchmark local model embeddings on selected tissue tiles.

## Slide

| Field | Value |
| --- | --- |
| Path | `/Users/farukalpay/Documents/GitHub/pathocore/.pathocore/testdata/CMU-1-Small-Region.svs` |
| Backend | openslide |
| Vendor | aperio |
| Base dimensions | 2220 x 2967 |
| Levels | 1 |

![Slide overview](overview.png)

## Native Runtime Pass

| Metric | Value |
| --- | ---: |
| Tiles requested | 16 |
| Tiles read | 16 |
| Tiles embedded by current C++ fallback | 9 |
| Mean tissue coverage | 0.281118 |
| Elapsed seconds | 0.020710 |
| Tiles / second | 772.56 |
| Cache bytes | 3211264 |
| Native exported-model inference used | false |

![Native tile heatmap](native_heatmap.png)

## Local Model Embeddings

| Model | Device | Tiles | Embedding dim | Seconds / tile | Tiles / second |
| --- | --- | ---: | ---: | ---: | ---: |
| virchow | mps | 4 | 2560 | 0.1017 | 9.84 |
| phikon-v2 | mps | 4 | 1024 | 0.0372 | 26.90 |

![Selected tiles](selected_tiles.png)

![Model latency](model_latency.png)

![Model tile scores](model_tile_scores.png)

## Interpretation

This is not a clinical diagnosis report. It is an engineering report showing
that the runtime can open a real WSI, choose tissue-bearing tiles, account for
cache and tile work, and compare local foundation-model embeddings. The next
production step is exporting model adapters so the native C++ inference path
replaces the current fallback in `pcore bench`.
