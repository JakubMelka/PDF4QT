<!-- README.md | third_party/image-processing/README.md | rev 1.8.0 -->
# image-processing

This directory contains the C++ resizer and header-only Qt adapter from
`image-processing-master-261231.zip`, revision `bf71ca1a7a4f73eac45a1551f5c15375ace39c82`.
The original archive has SHA-256
`5d967b5e83b6a03ac9c5ee8ba19e3945c5f973109e2b0f0f71d533d68c36472e`.
The imported files are covered by the [Apache License 2.0](../../3rdparty_licenses/ImageProcessing_LICENSE.txt).

PDF4QT builds the sources from `resize/` into the static `Pdf4QtImageProcessing` target.
The qmake files, benchmarks, tests and demo are omitted. The CMake build uses
the original function-level SIMD attributes on GCC and Clang. On MSVC the AVX
and AVX2 flags apply only to the matching kernel files. The library selects
SSE4.1, AVX, AVX2 with FMA, or ARM64 NEON at runtime.

The `cpp-template-utils` dependency is replaced locally. `cimageresizer.cpp`
uses `std::map` for weight offsets, `qimage_resize.h` includes Qt directly, and
`compat/compiler/` supplies private inlining and warning macros. The filtering
kernels are unchanged. The `Auto` mode chooses Catmull–Rom for each enlarged
axis and Lanczos3 for each reduced axis.
