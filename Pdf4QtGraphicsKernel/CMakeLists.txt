# MIT License
#
# Copyright (c) 2018-2026 Jakub Melka and Contributors
#
# Permission is hereby granted, free of charge, to any person obtaining a copy
# of this software and associated documentation files (the "Software"), to deal
# in the Software without restriction, including without limitation the rights
# to use, copy, modify, merge, publish, distribute, sublicense, and/or sell
# copies of the Software, and to permit persons to whom the Software is
# furnished to do so, subject to the following conditions:
#
# The above copyright notice and this permission notice shall be included in all
# copies or substantial portions of the Software.
#
# THE SOFTWARE IS PROVIDED "AS IS", WITHOUT WARRANTY OF ANY KIND, EXPRESS OR
# IMPLIED, INCLUDING BUT NOT LIMITED TO THE WARRANTIES OF MERCHANTABILITY,
# FITNESS FOR A PARTICULAR PURPOSE AND NONINFRINGEMENT. IN NO EVENT SHALL THE
# AUTHORS OR COPYRIGHT HOLDERS BE LIABLE FOR ANY CLAIM, DAMAGES OR OTHER
# LIABILITY, WHETHER IN AN ACTION OF CONTRACT, TORT OR OTHERWISE, ARISING FROM,
# OUT OF OR IN CONNECTION WITH THE SOFTWARE OR THE USE OR OTHER DEALINGS IN THE
# SOFTWARE.

# The loops over pixels of the renderer (roadmap/transparency-renderer-speed.md, chapter 5.4): one source,
# pdfgraphicskernel_impl.cpp, compiled once for each instruction set; the set is chosen when the program runs. The
# library depends on nothing, not even on Qt.
#
# The main risk is code of a higher instruction set in a function that runs on every processor. Therefore the link-time
# optimization is off in the properties and also in the flags after all other flags (distributions add -flto from
# outside), and the library is checked by UnitTests/graphics_kernel_code.py. Its input is the file
# graphics_kernel_code_<configuration>.ini written at the end.

include(CheckCXXSourceCompiles)
include(GenerateExportHeader)

# The variables of the processor of CMake name the host, not always the target
check_cxx_source_compiles("
#if (!defined(__x86_64__) && !defined(_M_X64)) || defined(_M_ARM64EC)
#error not x64
#endif
int main() { return 0; }" PDF4QT_GRAPHICS_KERNEL_IS_X64)
check_cxx_source_compiles("
#if !defined(__aarch64__) && !defined(_M_ARM64)
#error not ARM64
#endif
int main() { return 0; }" PDF4QT_GRAPHICS_KERNEL_IS_ARM64)

# Flags of a set
if(CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
    # Without /Zc:inline the inlined helpers are in the objects too, as shared functions
    set(PDF4QT_KERNEL_COMMON_FLAGS /GL- /Gy- /Zc:inline $<$<CONFIG:MinSizeRel>:/O2>)
    set(PDF4QT_KERNEL_SCALAR_FLAGS /Os) # The optimization for size does not vectorize
    set(PDF4QT_KERNEL_SSE2_FLAGS "")
    set(PDF4QT_KERNEL_AVX2_FLAGS /arch:AVX2)
    set(PDF4QT_KERNEL_AVX512_FLAGS /arch:AVX512)
    set(PDF4QT_KERNEL_LINK_FLAGS /LTCG:OFF /OPT:NOICF /INCREMENTAL:NO)
else()
    # Without -ffp-contract=off the sets give other bits, without -fno-math-errno a square root is not vectorized, without
    # -fno-trapping-math GCC 13 does not vectorize more minimums and maximums (it does not change the values).
    # A flag of clang-cl has the prefix /clang:
    set(PDF4QT_KERNEL_COMMON_FLAGS $<$<NOT:$<CONFIG:Debug>>:-O3> -ffp-contract=off -fno-math-errno -fno-trapping-math)
    set(PDF4QT_KERNEL_SSE2_FLAGS -march=x86-64)
    set(PDF4QT_KERNEL_AVX2_FLAGS -march=x86-64-v3)
    set(PDF4QT_KERNEL_AVX512_FLAGS -march=x86-64-v4 -mprefer-vector-width=512)
    if(CMAKE_CXX_COMPILER_ID STREQUAL "GNU")
        set(PDF4QT_KERNEL_SCALAR_FLAGS -fno-tree-vectorize)
    else()
        set(PDF4QT_KERNEL_SCALAR_FLAGS -fno-vectorize -fno-slp-vectorize)
    endif()

    if(CMAKE_CXX_COMPILER_FRONTEND_VARIANT STREQUAL "MSVC")
        foreach(PDF4QT_KERNEL_FLAGS COMMON SSE2 AVX2 AVX512 SCALAR)
            list(TRANSFORM PDF4QT_KERNEL_${PDF4QT_KERNEL_FLAGS}_FLAGS REPLACE "(^|:)-([Ofm])" "\\1/clang:-\\2")
        endforeach()
        list(APPEND PDF4QT_KERNEL_COMMON_FLAGS -fno-lto /Gy-)
        set(PDF4QT_KERNEL_LINK_FLAGS /OPT:NOICF /INCREMENTAL:NO)
    else()
        list(APPEND PDF4QT_KERNEL_COMMON_FLAGS -fno-lto)
        set(PDF4QT_KERNEL_LINK_FLAGS -fno-lto)
    endif()
endif()

add_library(Pdf4QtGraphicsKernel SHARED
    pdfgraphicskernel.h
    pdfgraphicskernel.cpp
    pdfgraphicskernelmemory.h
    pdfgraphicskernelmemory.cpp
)

GENERATE_EXPORT_HEADER(Pdf4QtGraphicsKernel
                       EXPORT_MACRO_NAME
                       PDF4QTGRAPHICSKERNELSHARED_EXPORT
                       EXPORT_FILE_NAME "${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}/pdf4qtgraphicskernel_export.h")

target_include_directories(Pdf4QtGraphicsKernel INTERFACE ${CMAKE_CURRENT_SOURCE_DIR})
target_include_directories(Pdf4QtGraphicsKernel PUBLIC ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})
target_link_options(Pdf4QtGraphicsKernel PRIVATE ${PDF4QT_KERNEL_LINK_FLAGS})

# Properties of the library and of its variants: no link-time optimization in any configuration, no source generated or
# joined by CMake, no precompiled header (it is made with other flags)
function(pdf4qt_set_graphics_kernel_properties TARGET_NAME)
    set_target_properties(${TARGET_NAME} PROPERTIES
                          INTERPROCEDURAL_OPTIMIZATION OFF
                          INTERPROCEDURAL_OPTIMIZATION_DEBUG OFF
                          INTERPROCEDURAL_OPTIMIZATION_RELEASE OFF
                          INTERPROCEDURAL_OPTIMIZATION_RELWITHDEBINFO OFF
                          INTERPROCEDURAL_OPTIMIZATION_MINSIZEREL OFF
                          UNITY_BUILD OFF
                          DISABLE_PRECOMPILE_HEADERS ON
                          AUTOMOC OFF
                          AUTOUIC OFF
                          AUTORCC OFF
                          QT_EXCLUDE_FROM_TRANSLATION ON
                          POSITION_INDEPENDENT_CODE ON
                          CXX_VISIBILITY_PRESET hidden
                          VISIBILITY_INLINES_HIDDEN ON)
endfunction()

pdf4qt_set_graphics_kernel_properties(Pdf4QtGraphicsKernel)
target_compile_options(Pdf4QtGraphicsKernel PRIVATE ${PDF4QT_KERNEL_COMMON_FLAGS})

# The input of the gate, a section for each set
set(PDF4QT_KERNEL_GATE "")

# Adds the kernels compiled for a set, NAME is the item of PDFGraphicsKernelSet, the other arguments are the flags
function(pdf4qt_add_graphics_kernel NAME)
    set(VARIANT Pdf4QtGraphicsKernel${NAME})
    set(VARIANT_DEFINITIONS PDF4QT_KERNEL_CLASS=PDFGraphicsKernel${NAME} PDF4QT_KERNEL_TABLE=getTable${NAME} PDF4QT_KERNEL_SET=${NAME})
    add_library(${VARIANT} OBJECT pdfgraphicskernel_impl.cpp)
    target_include_directories(${VARIANT} PRIVATE ${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR})
    target_compile_definitions(${VARIANT} PRIVATE ${VARIANT_DEFINITIONS} Pdf4QtGraphicsKernel_EXPORTS)
    pdf4qt_set_graphics_kernel_properties(${VARIANT})
    target_compile_options(${VARIANT} PRIVATE ${PDF4QT_KERNEL_COMMON_FLAGS} ${ARGN})
    target_sources(Pdf4QtGraphicsKernel PRIVATE $<TARGET_OBJECTS:${VARIANT}>)

    set(PDF4QT_KERNEL_GATE "${PDF4QT_KERNEL_GATE}
[${NAME}]
objects=$<TARGET_OBJECTS:${VARIANT}>
definitions=${VARIANT_DEFINITIONS}
flags=${PDF4QT_KERNEL_COMMON_FLAGS};${ARGN}
" PARENT_SCOPE)
endfunction()

if(PDF4QT_BUILD_TESTS)
    # The set for a comparison of the bits
    target_compile_definitions(Pdf4QtGraphicsKernel PRIVATE PDF4QT_GRAPHICS_KERNEL_SCALAR)
    if(PDF4QT_GRAPHICS_KERNEL_IS_X64)
        pdf4qt_add_graphics_kernel(Scalar ${PDF4QT_KERNEL_SSE2_FLAGS} ${PDF4QT_KERNEL_SCALAR_FLAGS})
    else()
        pdf4qt_add_graphics_kernel(Scalar ${PDF4QT_KERNEL_SCALAR_FLAGS})
    endif()
    # It checks the rules of the rows in a release build too: the tests with the suffix ScalarKernels run with it
    target_compile_definitions(Pdf4QtGraphicsKernelScalar PRIVATE PDF4QT_KERNEL_CHECKED)
endif()

if(PDF4QT_GRAPHICS_KERNEL_IS_X64)
    target_compile_definitions(Pdf4QtGraphicsKernel PRIVATE PDF4QT_GRAPHICS_KERNEL_X64)
    target_compile_options(Pdf4QtGraphicsKernel PRIVATE ${PDF4QT_KERNEL_SSE2_FLAGS})
    pdf4qt_add_graphics_kernel(Sse2 ${PDF4QT_KERNEL_SSE2_FLAGS})
    pdf4qt_add_graphics_kernel(Avx2 ${PDF4QT_KERNEL_AVX2_FLAGS})
    pdf4qt_add_graphics_kernel(Avx512 ${PDF4QT_KERNEL_AVX512_FLAGS})
elseif(PDF4QT_GRAPHICS_KERNEL_IS_ARM64)
    target_compile_definitions(Pdf4QtGraphicsKernel PRIVATE PDF4QT_GRAPHICS_KERNEL_ARM64)
    pdf4qt_add_graphics_kernel(Neon)
else()
    pdf4qt_add_graphics_kernel(Default)
endif()

# The functions of a finished library of Windows are found by the map of the linker
set(PDF4QT_KERNEL_MAP "")
if(MSVC)
    set(PDF4QT_KERNEL_MAP "${CMAKE_CURRENT_BINARY_DIR}/Pdf4QtGraphicsKernel_$<CONFIG>.map")
    target_link_options(Pdf4QtGraphicsKernel PRIVATE "/MAP:${PDF4QT_KERNEL_MAP}")
endif()

# In an instrumented or a debug build the loops are not vectorized, the gate leaves out only the checks of that
set(PDF4QT_KERNEL_INSTRUMENTED OFF)
if(PDF4QT_ENABLE_COVERAGE OR PDF4QT_ENABLE_MSVC_ASAN OR PDF4QT_ENABLE_VALGRIND_ANNOTATIONS OR "${CMAKE_CXX_FLAGS}" MATCHES "-fsanitize")
    set(PDF4QT_KERNEL_INSTRUMENTED ON)
endif()

file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/graphics_kernel_code_$<CONFIG>.ini" CONTENT
"[library]
file=$<TARGET_FILE:Pdf4QtGraphicsKernel>
map=${PDF4QT_KERNEL_MAP}
objects=$<TARGET_OBJECTS:Pdf4QtGraphicsKernel>
source=${CMAKE_CURRENT_SOURCE_DIR}
export=${CMAKE_BINARY_DIR}/${INSTALL_INCLUDEDIR}
compiler=${CMAKE_CXX_COMPILER}
compiler_id=${CMAKE_CXX_COMPILER_ID}
frontend=${CMAKE_CXX_COMPILER_FRONTEND_VARIANT}
linker=${CMAKE_LINKER}
flags=${CMAKE_CXX_FLAGS} $<$<CONFIG:Debug>:${CMAKE_CXX_FLAGS_DEBUG}>$<$<CONFIG:Release>:${CMAKE_CXX_FLAGS_RELEASE}>$<$<CONFIG:RelWithDebInfo>:${CMAKE_CXX_FLAGS_RELWITHDEBINFO}>$<$<CONFIG:MinSizeRel>:${CMAKE_CXX_FLAGS_MINSIZEREL}>
debug=$<CONFIG:Debug>
instrumented=${PDF4QT_KERNEL_INSTRUMENTED}
${PDF4QT_KERNEL_GATE}")

set_target_properties(Pdf4QtGraphicsKernel PROPERTIES VERSION ${PDF4QT_VERSION} SOVERSION ${PDF4QT_VERSION}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR})

install(TARGETS Pdf4QtGraphicsKernel RUNTIME DESTINATION ${PDF4QT_INSTALL_BIN_DIR} LIBRARY DESTINATION ${PDF4QT_INSTALL_LIB_DIR})
