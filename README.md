# VectorVision

Vector-only `.svgc` still scenes and `.svgv` timestamped vector-frame sequences.

This v1 foundation is a reference binary format/codec, not yet a raster-to-curve encoder. `.svgv` currently stores full scenes per frame; temporal delta coding is future work. The residual option is benchmark-only and never enters the core bitstream.

## STPX — third format in development

`.stpx` is VectorVision’s custom STEP-derived 3D format. Its goal is to preserve mathematical/logical geometry while adding color and rigging; triangle meshes are neither required nor the canonical representation. Its fixed signature is `53 54 50 58 0D 0A 1A 0A`.

The v1.0 binary specification is frozen in [STPX_FORMAT.md](STPX_FORMAT.md), and the C++20 reader/writer/validator (`read_stpx`, `write_stpx`, `validate_stpx`) is implemented in `src/stpx_format.cpp` with unit tests in `tests/test_stpx.cpp`. Triangle meshes are not part of STPX; geometry is exact B-rep topology plus analytic/NURBS primitives, PBR materials, assembly structure, and dual-mode rigging (kinematic joints or control-point skinning). A small CLI is built: `./build/stpx_cli validate <file>` and `./build/stpx_cli inspect <file>`.

## Build and test

Requires C++20, CMake, zlib, libpng, and libjpeg.

```sh
cmake -S . -B build -DCMAKE_BUILD_TYPE=Release
cmake --build build --parallel
ctest --test-dir build --output-on-failure
./build/svgv_bench --csv build/benchmark.csv
./build/svgv_bench --experimental-residual --csv build/benchmark-residual.csv
```

Synthetic benchmark results are not evidence of a general compression win; test real, licensed corpora before making performance claims.
