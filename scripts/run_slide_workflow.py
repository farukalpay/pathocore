#!/usr/bin/env python3
"""Run the local PathoCore slide workflow and write a reproducible report."""

from __future__ import annotations

import argparse
import csv
import json
import subprocess
from pathlib import Path
from typing import Any

from PIL import Image

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SLIDE = ROOT / ".pathocore" / "testdata" / "CMU-1-Small-Region.svs"
DEFAULT_OUT = ROOT / "assets" / "reports" / "cmu-small-region"


def run(command: list[str]) -> None:
    print("+", " ".join(command))
    subprocess.run(command, cwd=ROOT, check=True)


def output(command: list[str]) -> str:
    return subprocess.check_output(command, cwd=ROOT).decode()


def convert_ppm(src: Path, dst: Path) -> None:
    Image.open(src).save(dst)


def read_json(path: Path) -> dict[str, Any]:
    return json.loads(path.read_text())


def read_model_rows(path: Path) -> list[dict[str, str]]:
    with path.open() as handle:
        return list(csv.DictReader(handle))


def fmt(value: float, digits: int = 4) -> str:
    return f"{value:.{digits}f}"


def write_report(out_dir: Path) -> None:
    metadata = read_json(out_dir / "slide_metadata.json")
    native = read_json(out_dir / "native_benchmark.json")
    model_rows = read_model_rows(out_dir / "model_benchmark.csv")

    model_table = "\n".join(
        "| {model} | {device} | {tile_count} | {embedding_dim} | {seconds_per_tile} | {tiles_per_second} |".format(
            model=row["model"],
            device=row["device"],
            tile_count=row["tile_count"],
            embedding_dim=row["embedding_dim"],
            seconds_per_tile=fmt(float(row["seconds_per_tile"])),
            tiles_per_second=fmt(float(row["tiles_per_second"]), 2),
        )
        for row in model_rows
    )

    text = f"""# PathoCore Slide Workflow Report

This report is generated from one local WSI workflow: scan the slide, render an
overview, run native tile/tissue/cache aggregation, verify downloaded model
weights, and benchmark local model embeddings on selected tissue tiles.

## Slide

| Field | Value |
| --- | --- |
| Path | `{metadata["path"]}` |
| Backend | {metadata["backend"]} |
| Vendor | {metadata["vendor"]} |
| Base dimensions | {metadata["levels"][0]["width"]} x {metadata["levels"][0]["height"]} |
| Levels | {len(metadata["levels"])} |

![Slide overview](overview.png)

## Native Runtime Pass

| Metric | Value |
| --- | ---: |
| Tiles requested | {native["tiles_requested"]} |
| Tiles read | {native["tiles_read"]} |
| Tiles embedded by current C++ fallback | {native["tiles_embedded"]} |
| Mean tissue coverage | {fmt(float(native["mean_tissue_coverage"]), 6)} |
| Elapsed seconds | {fmt(float(native["elapsed_seconds"]), 6)} |
| Tiles / second | {fmt(float(native["tiles_per_second"]), 2)} |
| Cache bytes | {native["cache"]["bytes"]} |
| Native exported-model inference used | {str(native["used_native_inference"]).lower()} |

![Native tile heatmap](native_heatmap.png)

## Local Model Embeddings

| Model | Device | Tiles | Embedding dim | Seconds / tile | Tiles / second |
| --- | --- | ---: | ---: | ---: | ---: |
{model_table}

![Selected tiles](selected_tiles.png)

![Model latency](model_latency.png)

![Model tile scores](model_tile_scores.png)

## Interpretation

This is not a clinical diagnosis report. It is an engineering report showing
that the runtime can open a real WSI, choose tissue-bearing tiles, account for
cache and tile work, and compare local foundation-model embeddings. The next
production step is exporting model adapters so the native C++ inference path
replaces the current fallback in `pcore bench`.
"""
    (out_dir / "report.md").write_text(text)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--slide", type=Path, default=DEFAULT_SLIDE)
    parser.add_argument("--out-dir", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--models", nargs="+", default=["virchow", "phikon-v2"])
    parser.add_argument("--tiles", type=int, default=16)
    parser.add_argument("--model-tiles", type=int, default=4)
    parser.add_argument("--tile-size", type=int, default=224)
    args = parser.parse_args()

    pcore = ROOT / "build" / "pcore"
    if not pcore.exists():
        raise SystemExit("build/pcore does not exist; run ./scripts/bootstrap.sh first")
    if not args.slide.exists():
        if args.slide == DEFAULT_SLIDE:
            run(["python3", "scripts/fetch_sample_slide.py"])
        else:
            raise SystemExit(f"slide does not exist: {args.slide}")

    out_dir = args.out_dir
    out_dir.mkdir(parents=True, exist_ok=True)

    overview_ppm = out_dir / "overview.ppm"
    heatmap_ppm = out_dir / "native_heatmap.ppm"

    (out_dir / "slide_metadata.json").write_text(
        output([str(pcore), "scan", str(args.slide), "--json"])
    )
    run(
        [
            str(pcore),
            "viewer",
            str(args.slide),
            "--capture",
            str(overview_ppm),
            "--smoke-test",
            "--width",
            "900",
            "--height",
            "600",
        ]
    )
    convert_ppm(overview_ppm, out_dir / "overview.png")

    run(
        [
            str(pcore),
            "bench",
            str(args.slide),
            "--model",
            "virchow",
            "--tiles",
            str(args.tiles),
            "--tile-size",
            str(args.tile_size),
            "--json-out",
            str(out_dir / "native_benchmark.json"),
            "--heatmap",
            str(heatmap_ppm),
        ]
    )
    convert_ppm(heatmap_ppm, out_dir / "native_heatmap.png")

    for model in args.models:
        run([str(pcore), "models", "verify", model])

    run(
        [
            "python3",
            "scripts/benchmark_models.py",
            "--slide",
            str(args.slide),
            "--models",
            *args.models,
            "--tiles",
            str(args.model_tiles),
            "--tile-size",
            str(args.tile_size),
            "--out-dir",
            str(out_dir),
            "--figure-dir",
            str(out_dir),
        ]
    )
    write_report(out_dir)
    print(out_dir / "report.md")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
