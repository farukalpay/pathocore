# Benchmark Protocol

Every benchmark run should report:

- slide path or dataset identifier
- model id and adapter manifest digest or local artifact path
- tile size and tile count
- tiles read and tiles embedded
- elapsed time, cache hits, cache misses, cache bytes, and selected tile count
- host details and build type when results are published

The deterministic `.pcslide` fixture is for CI and smoke tests only. The current
repository also includes a real SVS smoke path and local model benchmark
artifacts under `assets/benchmarks` and `assets/figures`.

CAMELYON16, CAMELYON17, and PANDA manifests should point to local, gitignored
slide caches when added.
