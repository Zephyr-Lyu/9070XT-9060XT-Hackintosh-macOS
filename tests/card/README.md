# Tests on the card

These tests need a Mac with the driver installed and an RX 9070 / 9070 XT or RX 9060 XT. They are not part of `make test`
(that one runs on any Mac and in CI, with no GPU).

## `suite/`: the Metal test suite

83 small tests of the Metal features games and applications use: render state, depth / stencil, blending, MSAA, draws, texture
formats, uploads, copies, sampling, compute, Metal Performance Shaders and the Metal 3 / Metal 4 features (mesh shaders,
argument buffers, ray tracing, sparse resources, tensors). Each test renders or computes something small (64x64) on the card,
reads it back and compares it with the value Metal defines.

```bash
cd tests/card/suite
clang -fobjc-arc -O1 -framework Foundation -framework Metal -framework IOKit -framework MetalPerformanceShaders \
  -framework MetalPerformanceShadersGraph -framework MetalFX -o Resolve suite.m
./Resolve list                    # the test names
./Resolve depth_clip_clamp        # one test (one process per test is best: a crash then costs one test)
for t in $(./Resolve list); do ./Resolve "$t"; done | grep -c '^PASS'
```

- The binary must be called `Resolve`: the driver gives the GPU only to applications on its allow-list, and that name is on it.
- `N48_BUNDLE=<path to a built Navi48Metal.bundle> ./Resolve <test>` runs a test against a bundle that is not installed. This
  is how a changed Metal driver is checked before it is installed.
- `./Resolve bench_mpp` (not in the list) measures matrix multiply / convolution speed.

The result expected for a release is every listed test `PASS`.
