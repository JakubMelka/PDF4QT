# CMakeLists.txt | third_party/image-processing/CMakeLists.txt | rev 1.8.0
if(CMAKE_CURRENT_SOURCE_DIR STREQUAL CMAKE_SOURCE_DIR)
    cmake_minimum_required(VERSION 3.16)
    project(Pdf4QtImageProcessing LANGUAGES CXX)
endif()

set_property(DIRECTORY PROPERTY QT_EXCLUDE_FROM_TRANSLATION ON)

option(PDF4QT_ENABLE_SIMD "Compile the runtime-dispatched SIMD image resizer" ON)
if(NOT PDF4QT_ENABLE_SIMD)
    message(STATUS "Image scaling SIMD disabled. Using smooth fallback.")
    add_library(Pdf4QtImageProcessing INTERFACE)
    return()
endif()

# Probe the compiler target without executing target binaries.
include(CheckCXXSourceCompiles)
check_cxx_source_compiles([[
    #if !defined(_M_X64) && !defined(__x86_64__) && !defined(_M_ARM64) && !defined(__aarch64__)
    #error No SIMD kernel for this architecture
    #endif
    int main() { return 0; }
]] PDF4QT_HAS_IMAGE_PROCESSING_ARCH)

if(NOT PDF4QT_HAS_IMAGE_PROCESSING_ARCH)
    if(PDF4QT_UCRT64_ROOT)
        message(FATAL_ERROR "UCRT64 SIMD image scaling requires an x86-64 target. Check the UCRT64 compiler configuration.")
    endif()
    message(STATUS "No image-processing kernel for this target. Using smooth image scaling.")
    add_library(Pdf4QtImageProcessing INTERFACE)
    return()
endif()

if(PDF4QT_UCRT64_ROOT)
    message(STATUS "Image scaling SIMD enabled (static, runtime dispatch: SSE4.1, AVX, AVX2+FMA)")
else()
    message(STATUS "Image scaling SIMD enabled (static, runtime dispatch on x64, NEON on ARM64)")
endif()
add_library(Pdf4QtImageProcessing STATIC
    resize/cimageresizer.cpp
    resize/cimageresizer_simd_avx.cpp
    resize/cimageresizer_simd_avx2.cpp
    resize/cimageresizer_simd_neon.cpp
    resize/cimageresizer_simd_sse41.cpp
    resize/cpu_cache.cpp
)
target_compile_features(Pdf4QtImageProcessing PUBLIC cxx_std_20)
target_include_directories(Pdf4QtImageProcessing PUBLIC resize PRIVATE compat)
target_compile_definitions(Pdf4QtImageProcessing PUBLIC PDF4QT_IMAGE_PROCESSING=1)
set_target_properties(Pdf4QtImageProcessing PROPERTIES
    POSITION_INDEPENDENT_CODE ON
    CXX_VISIBILITY_PRESET hidden
    VISIBILITY_INLINES_HIDDEN ON
    INTERPROCEDURAL_OPTIMIZATION OFF
    UNITY_BUILD OFF
    AUTOMOC OFF
    AUTOUIC OFF
    AUTORCC OFF
)

# Keep the dispatcher at the baseline ISA. GCC and Clang use function target
# attributes. MSVC needs a separate architecture switch per AVX translation unit.
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC" AND MSVC_CXX_ARCHITECTURE_ID STREQUAL "x64")
    set_source_files_properties(resize/cimageresizer_simd_avx.cpp PROPERTIES COMPILE_OPTIONS /arch:AVX)
    set_source_files_properties(resize/cimageresizer_simd_avx2.cpp PROPERTIES COMPILE_OPTIONS /arch:AVX2)
elseif(CMAKE_CXX_COMPILER_ID MATCHES "Clang" AND NOT MSVC)
    target_compile_options(Pdf4QtImageProcessing PRIVATE -ffp-contract=fast)
endif()
