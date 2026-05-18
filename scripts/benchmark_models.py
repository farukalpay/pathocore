#!/usr/bin/env python3
"""Run a small, real WSI tile benchmark against locally downloaded model weights."""

from __future__ import annotations

import argparse
import csv
import json
import math
import time
import warnings
from dataclasses import dataclass
from pathlib import Path
from typing import Any

import numpy as np
from PIL import Image, ImageDraw

warnings.filterwarnings("ignore", category=UserWarning)

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_SLIDE = ROOT / ".pathocore" / "testdata" / "CMU-1-Small-Region.svs"


@dataclass(frozen=True)
class TileSample:
    x: int
    y: int
    image: Image.Image
    tissue_coverage: float


def tissue_coverage(image: Image.Image) -> float:
    pixels = np.asarray(image.convert("RGB"), dtype=np.float32) / 255.0
    max_channel = pixels.max(axis=2)
    min_channel = pixels.min(axis=2)
    saturation = max_channel - min_channel
    brightness = pixels.mean(axis=2)
    mask = (saturation > 0.055) & (brightness < 0.93)
    return float(mask.mean())


def preprocess_batch(images: list[Image.Image], tile_size: int):
    import torch

    mean = torch.tensor([0.485, 0.456, 0.406], dtype=torch.float32).view(3, 1, 1)
    std = torch.tensor([0.229, 0.224, 0.225], dtype=torch.float32).view(3, 1, 1)
    tensors = []
    for image in images:
        resized = image.convert("RGB").resize(
            (tile_size, tile_size), Image.Resampling.BICUBIC
        )
        array = np.asarray(resized, dtype=np.float32) / 255.0
        tensor = torch.from_numpy(array).permute(2, 0, 1)
        tensors.append((tensor - mean) / std)
    return torch.stack(tensors, dim=0)


def select_tiles(
    slide_path: Path, tile_size: int, tile_count: int
) -> tuple[list[TileSample], dict[str, Any]]:
    import openslide

    slide = openslide.OpenSlide(str(slide_path))
    width, height = slide.dimensions
    grid = max(2, math.ceil(math.sqrt(tile_count * 4)))
    candidates: list[TileSample] = []
    for gy in range(grid):
        for gx in range(grid):
            x = int((gx / max(1, grid - 1)) * max(0, width - tile_size))
            y = int((gy / max(1, grid - 1)) * max(0, height - tile_size))
            image = slide.read_region((x, y), 0, (tile_size, tile_size)).convert("RGB")
            candidates.append(
                TileSample(
                    x=x, y=y, image=image, tissue_coverage=tissue_coverage(image)
                )
            )

    candidates.sort(key=lambda tile: (-tile.tissue_coverage, tile.y, tile.x))
    selected = candidates[:tile_count]
    metadata = {
        "slide": str(slide_path),
        "vendor": slide.properties.get("openslide.vendor", ""),
        "dimensions": [width, height],
        "level_count": slide.level_count,
        "selected_tiles": len(selected),
        "candidate_tiles": len(candidates),
        "tile_size": tile_size,
        "mean_selected_tissue_coverage": float(
            np.mean([tile.tissue_coverage for tile in selected])
        ),
    }
    return selected, metadata


def load_virchow(device: str):
    import torch
    import timm
    from safetensors.torch import load_file
    from timm.layers import SwiGLUPacked

    model_dir = ROOT / "models" / "virchow" / "weights"
    artifact = model_dir / "model.safetensors"
    if not artifact.exists():
        raise FileNotFoundError(f"missing Virchow artifact: {artifact}")

    config = json.loads((model_dir / "config.json").read_text())
    model = timm.create_model(
        config["architecture"],
        pretrained=False,
        mlp_layer=SwiGLUPacked,
        act_layer=torch.nn.SiLU,
        **config["model_args"],
    )
    state = load_file(str(artifact), device="cpu")
    model.load_state_dict(state, strict=True)
    model.eval().to(device)

    def embed(images: list[Image.Image]):
        batch = preprocess_batch(images, 224).to(device)
        with torch.inference_mode():
            output = model(batch)
            class_token = output[:, 0]
            patch_tokens = output[:, 1:]
            embedding = torch.cat([class_token, patch_tokens.mean(1)], dim=-1)
        return embedding.detach().cpu()

    return (
        model,
        embed,
        {
            "model": "virchow",
            "display_name": "Virchow",
            "artifact": str(artifact),
            "artifact_size_bytes": artifact.stat().st_size,
            "embedding_policy": "class token + mean patch token",
        },
    )


def load_phikon_v2(device: str):
    import torch
    from transformers import AutoImageProcessor, AutoModel

    model_dir = ROOT / "models" / "phikon-v2" / "weights"
    artifact = model_dir / "model.safetensors"
    if not artifact.exists():
        raise FileNotFoundError(f"missing Phikon-v2 artifact: {artifact}")

    processor = AutoImageProcessor.from_pretrained(model_dir, local_files_only=True)
    model = AutoModel.from_pretrained(model_dir, local_files_only=True)
    model.eval().to(device)

    def embed(images: list[Image.Image]):
        inputs = processor(
            images=[image.convert("RGB") for image in images], return_tensors="pt"
        )
        inputs = {key: value.to(device) for key, value in inputs.items()}
        with torch.inference_mode():
            output = model(**inputs)
            if getattr(output, "pooler_output", None) is not None:
                embedding = output.pooler_output
            else:
                embedding = output.last_hidden_state[:, 0]
        return embedding.detach().cpu()

    return (
        model,
        embed,
        {
            "model": "phikon-v2",
            "display_name": "Phikon-v2",
            "artifact": str(artifact),
            "artifact_size_bytes": artifact.stat().st_size,
            "embedding_policy": "pooled output or class token",
        },
    )


LOADERS = {
    "virchow": load_virchow,
    "phikon-v2": load_phikon_v2,
}


def choose_device(requested: str) -> str:
    if requested != "auto":
        return requested
    import torch

    if torch.backends.mps.is_available():
        return "mps"
    if torch.cuda.is_available():
        return "cuda"
    return "cpu"


def benchmark_model(
    model_id: str, tiles: list[TileSample], device: str
) -> dict[str, Any]:
    import torch

    load_start = time.perf_counter()
    model, embed, info = LOADERS[model_id](device)
    load_seconds = time.perf_counter() - load_start

    inference_start = time.perf_counter()
    embeddings = embed([tile.image for tile in tiles])
    if device == "mps":
        torch.mps.synchronize()
    elif device == "cuda":
        torch.cuda.synchronize()
    inference_seconds = time.perf_counter() - inference_start

    values = embeddings.float().numpy()
    norms = np.linalg.norm(values, axis=1)
    if norms.max() > norms.min():
        scores = (norms - norms.min()) / (norms.max() - norms.min())
    else:
        scores = np.zeros_like(norms)
    tile_records = []
    for tile, score, norm in zip(tiles, scores, norms, strict=True):
        tile_records.append(
            {
                "x": tile.x,
                "y": tile.y,
                "tissue_coverage": tile.tissue_coverage,
                "embedding_norm": float(norm),
                "relative_score": float(score),
            }
        )

    del model
    return {
        **info,
        "status": "ok",
        "device": device,
        "tile_count": len(tiles),
        "model_load_seconds": load_seconds,
        "inference_seconds": inference_seconds,
        "seconds_per_tile": inference_seconds / max(1, len(tiles)),
        "tiles_per_second": (
            len(tiles) / inference_seconds if inference_seconds > 0.0 else 0.0
        ),
        "embedding_dim": int(values.shape[1]),
        "embedding_mean": float(values.mean()),
        "embedding_std": float(values.std()),
        "tile_scores": tile_records,
    }


def write_csv(results: list[dict[str, Any]], path: Path) -> None:
    fields = [
        "model",
        "status",
        "device",
        "artifact_size_bytes",
        "tile_count",
        "model_load_seconds",
        "inference_seconds",
        "seconds_per_tile",
        "tiles_per_second",
        "embedding_dim",
        "embedding_mean",
        "embedding_std",
    ]
    path.parent.mkdir(parents=True, exist_ok=True)
    with path.open("w", newline="") as handle:
        writer = csv.DictWriter(handle, fieldnames=fields)
        writer.writeheader()
        for result in results:
            writer.writerow({field: result.get(field, "") for field in fields})


def save_tile_contact_sheet(tiles: list[TileSample], path: Path) -> None:
    path.parent.mkdir(parents=True, exist_ok=True)
    tile_side = 160
    columns = min(4, max(1, len(tiles)))
    rows = math.ceil(len(tiles) / columns)
    sheet = Image.new("RGB", (columns * tile_side, rows * (tile_side + 22)), "white")
    draw = ImageDraw.Draw(sheet)
    for index, tile in enumerate(tiles):
        col = index % columns
        row = index // columns
        x0 = col * tile_side
        y0 = row * (tile_side + 22)
        thumb = tile.image.resize((tile_side, tile_side), Image.Resampling.BICUBIC)
        sheet.paste(thumb, (x0, y0))
        draw.text(
            (x0 + 4, y0 + tile_side + 4),
            f"{tile.x},{tile.y} tissue={tile.tissue_coverage:.2f}",
            fill=(20, 20, 20),
        )
    sheet.save(path)


def save_latency_figure(results: list[dict[str, Any]], path: Path) -> None:
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt

    ok = [result for result in results if result.get("status") == "ok"]
    path.parent.mkdir(parents=True, exist_ok=True)
    fig, ax = plt.subplots(figsize=(7, 4))
    labels = [result["model"] for result in ok]
    values = [result["seconds_per_tile"] for result in ok]
    colors = ["#2f6f73", "#b84a62", "#6f7f2f", "#7158a6"][: len(values)]
    ax.bar(labels, values, color=colors)
    ax.set_ylabel("seconds / tile")
    ax.set_title("Real local model embedding latency")
    ax.grid(axis="y", alpha=0.25)
    for index, value in enumerate(values):
        ax.text(index, value, f"{value:.3f}s", ha="center", va="bottom", fontsize=9)
    fig.tight_layout()
    fig.savefig(path, dpi=180)
    plt.close(fig)


def save_score_heatmap(
    slide_path: Path,
    slide_meta: dict[str, Any],
    results: list[dict[str, Any]],
    path: Path,
) -> None:
    import openslide
    import matplotlib

    matplotlib.use("Agg")
    import matplotlib.pyplot as plt
    from matplotlib.patches import Rectangle

    ok = [result for result in results if result.get("status") == "ok"]
    path.parent.mkdir(parents=True, exist_ok=True)
    slide = openslide.OpenSlide(str(slide_path))
    thumb = slide.get_thumbnail((900, 900)).convert("RGB")
    width, height = slide_meta["dimensions"]
    columns = max(1, len(ok))
    fig, axes = plt.subplots(1, columns, figsize=(6 * columns, 5))
    if columns == 1:
        axes = [axes]
    for ax, result in zip(axes, ok, strict=True):
        ax.imshow(thumb)
        ax.set_title(result["model"])
        ax.axis("off")
        sx = thumb.width / width
        sy = thumb.height / height
        scores = result.get("tile_scores", [])
        for tile in scores:
            color = plt.cm.magma(float(tile["relative_score"]))
            rect = Rectangle(
                (tile["x"] * sx, tile["y"] * sy),
                224 * sx,
                224 * sy,
                linewidth=1.8,
                edgecolor=color,
                facecolor=color,
                alpha=0.45,
            )
            ax.add_patch(rect)
    fig.tight_layout()
    fig.savefig(path, dpi=180)
    plt.close(fig)


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--slide", type=Path, default=DEFAULT_SLIDE)
    parser.add_argument(
        "--models", nargs="+", default=["virchow", "phikon-v2"], choices=sorted(LOADERS)
    )
    parser.add_argument("--tiles", type=int, default=4)
    parser.add_argument("--tile-size", type=int, default=224)
    parser.add_argument(
        "--device", default="auto", choices=["auto", "cpu", "mps", "cuda"]
    )
    parser.add_argument("--out-dir", type=Path, default=ROOT / "assets" / "benchmarks")
    parser.add_argument("--figure-dir", type=Path, default=ROOT / "assets" / "figures")
    args = parser.parse_args()

    if not args.slide.exists():
        raise SystemExit(f"slide not found: {args.slide}")
    device = choose_device(args.device)
    tiles, slide_meta = select_tiles(args.slide, args.tile_size, args.tiles)

    results = []
    for model_id in args.models:
        try:
            results.append(benchmark_model(model_id, tiles, device))
        except Exception as error:
            results.append(
                {
                    "model": model_id,
                    "status": "failed",
                    "device": device,
                    "error": str(error),
                }
            )

    payload = {
        "generated_by": "scripts/benchmark_models.py",
        "slide": slide_meta,
        "results": results,
    }
    args.out_dir.mkdir(parents=True, exist_ok=True)
    json_path = args.out_dir / "model_benchmark.json"
    csv_path = args.out_dir / "model_benchmark.csv"
    json_path.write_text(json.dumps(payload, indent=2) + "\n")
    write_csv(results, csv_path)
    save_tile_contact_sheet(tiles, args.figure_dir / "selected_tiles.png")
    save_latency_figure(results, args.figure_dir / "model_latency.png")
    save_score_heatmap(
        args.slide, slide_meta, results, args.figure_dir / "model_tile_scores.png"
    )
    print(json.dumps(payload, indent=2))
    return 0 if all(result.get("status") == "ok" for result in results) else 1


if __name__ == "__main__":
    raise SystemExit(main())
