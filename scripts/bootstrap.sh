#!/usr/bin/env bash
set -euo pipefail

ROOT="$(cd "$(dirname "${BASH_SOURCE[0]}")/.." && pwd)"
BUILD_DIR="${ROOT}/build"

echo "PathoCore bootstrap"
echo "root: ${ROOT}"

if command -v brew >/dev/null 2>&1; then
  if ! brew list --versions openslide >/dev/null 2>&1; then
    echo "OpenSlide is not installed. Install with: brew install openslide"
  fi
  if ! brew list --versions onnxruntime >/dev/null 2>&1; then
    echo "ONNX Runtime is not installed. Install with: brew install onnxruntime"
  fi
fi

cmake -S "${ROOT}" -B "${BUILD_DIR}" -DCMAKE_BUILD_TYPE=RelWithDebInfo
cmake --build "${BUILD_DIR}" --parallel
cargo test --workspace --manifest-path "${ROOT}/Cargo.toml"

echo "Bootstrap complete."
