#!/usr/bin/env python3
"""Download a small public OpenSlide SVS fixture for local smoke workflows."""

from __future__ import annotations

import argparse
import shutil
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parents[1]
DEFAULT_URL = (
    "https://openslide.cs.cmu.edu/download/openslide-testdata/"
    "Aperio/CMU-1-Small-Region.svs"
)
DEFAULT_OUT = ROOT / ".pathocore" / "testdata" / "CMU-1-Small-Region.svs"


def main() -> int:
    parser = argparse.ArgumentParser()
    parser.add_argument("--url", default=DEFAULT_URL)
    parser.add_argument("--out", type=Path, default=DEFAULT_OUT)
    parser.add_argument("--force", action="store_true")
    args = parser.parse_args()

    if args.out.exists() and not args.force:
        print(args.out)
        return 0

    args.out.parent.mkdir(parents=True, exist_ok=True)
    tmp = args.out.with_suffix(args.out.suffix + ".tmp")
    with urllib.request.urlopen(args.url) as response, tmp.open("wb") as handle:
        shutil.copyfileobj(response, handle)
    tmp.replace(args.out)
    print(args.out)
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
