# Runtime Architecture

PathoCore is split into four native layers.

1. Slide ingress opens `.pcslide` fixtures or OpenSlide-compatible WSI files and
   exposes tiled, multiresolution reads through one C++ interface.
2. Tile cache and tissue detection route only useful tiles into downstream work.
3. Rust planner crates provide deterministic budgeted selection for prefetch,
   decode, embedding, and heatmap jobs.
4. Model adapters bind exported ONNX/Core ML artifacts to native inference.

Python is limited to offline model fetch/export helpers. The runtime serving
path is C++/Rust.
