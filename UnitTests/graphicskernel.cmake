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

# The tests of Pdf4QtGraphicsKernel, included by CMakeLists.txt. They need only Qt Core and Qt Test and no other library of
# PDF4QT, except the one of the access from Pdf4QtLibCore.

add_executable(UnitTestsGraphicsKernel
    "${CMAKE_CURRENT_LIST_DIR}/tst_graphicskerneltest.cpp"
)

target_link_libraries(UnitTestsGraphicsKernel PRIVATE Pdf4QtGraphicsKernel Qt6::Core Qt6::Test)

set_target_properties(UnitTestsGraphicsKernel PROPERTIES
    VERSION ${PDF4QT_VERSION}
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    QT_EXCLUDE_FROM_TRANSLATION ON
)
add_test(NAME UnitTestsGraphicsKernel COMMAND UnitTestsGraphicsKernel)

# The access of the core library to the kernels, the chosen instruction set in the log
if(TARGET Pdf4QtLibCore)
    add_executable(UnitTestsGraphicsKernelAccess
        "${CMAKE_CURRENT_LIST_DIR}/tst_graphicskernelaccesstest.cpp"
    )

    target_link_libraries(UnitTestsGraphicsKernelAccess PRIVATE Pdf4QtLibCore Pdf4QtGraphicsKernel Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsGraphicsKernelAccess REUSE_FROM UnitTestsPchCore)

    set_target_properties(UnitTestsGraphicsKernelAccess PROPERTIES
        VERSION ${PDF4QT_VERSION}
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        QT_EXCLUDE_FROM_TRANSLATION ON
    )
    add_test(NAME UnitTestsGraphicsKernelAccess COMMAND UnitTestsGraphicsKernelAccess)

    # The tests of the renderer once more with the scalar kernels, which check the rules of the rows (pdfgraphicskernel.h) in every
    # build: a kernel called with a written row that overlaps another one, or with a row that is not aligned, ends the program
    foreach(PDF4QT_SCALAR_TEST IN ITEMS Compositor DecodedImage DefaultColorSpaces RasterClip RasterColor RasterCoverage RasterImage RasterPattern RasterShading RasterSink RasterSoftMask TileRenderer)
        add_test(NAME UnitTests${PDF4QT_SCALAR_TEST}ScalarKernels COMMAND UnitTests${PDF4QT_SCALAR_TEST})
        set_tests_properties(UnitTests${PDF4QT_SCALAR_TEST}ScalarKernels PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_GRAPHICS_KERNEL=scalar")
    endforeach()
endif()

# The gate of the machine code of the library (packed instructions, no mixing of the instruction sets, no link-time
# optimization) and its bad examples, which it has to refuse. Pdf4QtGraphicsKernel/CMakeLists.txt writes its input.
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME UnitTestsGraphicsKernelCode
             COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_LIST_DIR}/graphics_kernel_code.py"
                     --config "${CMAKE_BINARY_DIR}/Pdf4QtGraphicsKernel/graphics_kernel_code_$<CONFIG>.ini")
    add_test(NAME UnitTestsGraphicsKernelCodeSelfTest
             COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_LIST_DIR}/graphics_kernel_code.py"
                     --config "${CMAKE_BINARY_DIR}/Pdf4QtGraphicsKernel/graphics_kernel_code_$<CONFIG>.ini" --self-test)
else()
    message(STATUS "Python 3 not found: the tests UnitTestsGraphicsKernelCode and UnitTestsGraphicsKernelCodeSelfTest (graphics_kernel_code.py) are skipped")
endif()
