#!/usr/bin/env python3
"""Prepare placeholder export manifests for native PathoCore inference."""

from __future__ import annotations

import argparse
import json
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]


def export_manifest(model: str) -> Path:
    weights = ROOT / "models" / model / "weights"
    adapters = ROOT / "models" / model / "adapters"
    adapters.mkdir(parents=True, exist_ok=True)
    manifest = {
        "schema": "pathocore.model-adapter.v1",
        "model": model,
        "source_dir": str(weights),
        "runtime_artifact": str(weights / "model.onnx"),
        "preprocessing": {
            "tile_layout": "rgba8",
            "normalization": "adapter-specific",
        },
        "status": "placeholder",
        "note": "Use this manifest as the native boundary after PyTorch/Core ML/ONNX export.",
    }
    out = adapters / "adapter.json"
    out.write_text(json.dumps(manifest, indent=2) + "\n")
    return out


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--model", default="virchow")
    args = parser.parse_args()
    out = export_manifest(args.model)
    print(out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
