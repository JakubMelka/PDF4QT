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

# Precompiled headers of the tests (cmake/PrecompiledHeaders.cmake). What <QtTest>
# declares depends on QT_GUI_LIB / QT_WIDGETS_LIB / QT_NETWORK_LIB, so a test reuses
# the precompiled header of a donor linking the same Qt modules: UnitTestsPchCore
# (Core, Gui), UnitTestsPchWidgets (Core, Gui, Widgets), the fixture library
# UnitTestsAppDocumentFixture (Core, Gui, Widgets, Network - the tests of the new
# application) and UnitTestsMcpTestClient (Core, Network). A test with a single source
# and other modules (UnitTestsTimestamp, UnitTestsOCR, UnitTestsOCRLanguages) has none.
if(PDF4QT_USE_PCH)
    file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/pchdonor/pchdonor.cpp"
         CONTENT "// The donor of a precompiled header of the tests (UnitTests/CMakeLists.txt)\n")
    add_library(UnitTestsPchCore OBJECT "${CMAKE_CURRENT_BINARY_DIR}/pchdonor/pchdonor.cpp")
    target_link_libraries(UnitTestsPchCore PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    set_target_properties(UnitTestsPchCore PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsPchCore MODULES CORE GUI TEST)
    if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
        add_library(UnitTestsPchWidgets OBJECT "${CMAKE_CURRENT_BINARY_DIR}/pchdonor/pchdonor.cpp")
        target_link_libraries(UnitTestsPchWidgets PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        set_target_properties(UnitTestsPchWidgets PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF QT_EXCLUDE_FROM_TRANSLATION ON)
        pdf4qt_target_precompile_headers(UnitTestsPchWidgets MODULES CORE GUI WIDGETS TEST)
    endif()
endif()

# The fixtures shared by the tests of the new application are compiled once, one
# object library per fixture: an executable gets the same objects as from its own
# sources before. A library links the dependencies of its fixture, so its compile
# definitions do not depend on the executable (the fixtures test no definition of
# a test - PrintSupport, CorePrivate and GuiPrivate of some executables change no
# fixture). An object library does not pass its objects on: an executable links
# every fixture it uses directly (e.g. appmcpfixture with appdocumentfixture and
# mcptestclient). The libraries are defined before the tests, which reuse their
# precompiled headers. The scripted MCP client has the modules of UnitTestsMcp
# (Core, Network) and is linked also into the tests of the MCP server in the
# application and into UnitTestsAppMultiInstance.
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_library(UnitTestsMcpTestClient OBJECT
        mcptestclient.cpp
        mcptestclient.h
    )
    target_link_libraries(UnitTestsMcpTestClient PUBLIC Pdf4QtLibMcp Pdf4QtLibCore Qt6::Core Qt6::Network Qt6::Test)
    set_target_properties(UnitTestsMcpTestClient PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsMcpTestClient MODULES CORE NETWORK TEST)

    add_library(UnitTestsAppDocumentFixture OBJECT
        appasyncdialogs.cpp
        appasyncdialogs.h
        appdocumentfixture.cpp
        appdocumentfixture.h
        appscrollbarguard.cpp
        appscrollbarguard.h
        testscannerbackend.cpp
        testscannerbackend.h
    )
    target_link_libraries(UnitTestsAppDocumentFixture PUBLIC Pdf4QtLibApp Pdf4QtScanner Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    set_target_properties(UnitTestsAppDocumentFixture PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsAppDocumentFixture MODULES CORE GUI WIDGETS NETWORK TEST)

    add_library(UnitTestsAppSettingsFixture OBJECT
        appsettingsfixture.cpp
        appsettingsfixture.h
    )
    target_link_libraries(UnitTestsAppSettingsFixture PUBLIC UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppSettingsFixture PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsAppSettingsFixture REUSE_FROM UnitTestsAppDocumentFixture)

    add_library(UnitTestsAppToolsFixture OBJECT
        apptoolsfixture.cpp
        apptoolsfixture.h
    )
    target_link_libraries(UnitTestsAppToolsFixture PUBLIC UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolsFixture PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsAppToolsFixture REUSE_FROM UnitTestsAppDocumentFixture)

    add_library(UnitTestsAppToolShellFixture OBJECT
        apptoolshellfixture.cpp
        apptoolshellfixture.h
    )
    target_link_libraries(UnitTestsAppToolShellFixture PUBLIC UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolShellFixture PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsAppToolShellFixture REUSE_FROM UnitTestsAppDocumentFixture)

    # The test tool of the own tab of a tool (step 2 of phase 2, package B1)
    add_library(UnitTestsAppToolOwnTabFixture OBJECT
        apptoolowntabfixture.cpp
        apptoolowntabfixture.h
    )
    target_link_libraries(UnitTestsAppToolOwnTabFixture PUBLIC UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOwnTabFixture PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOwnTabFixture REUSE_FROM UnitTestsAppDocumentFixture)

    add_library(UnitTestsAppMcpFixture OBJECT
        appmcpfixture.cpp
        appmcpfixture.h
        testdocumenttool.h
    )
    target_link_libraries(UnitTestsAppMcpFixture PUBLIC UnitTestsAppDocumentFixture UnitTestsMcpTestClient Pdf4QtLibMcp Qt6::Network)
    set_target_properties(UnitTestsAppMcpFixture PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
    pdf4qt_target_precompile_headers(UnitTestsAppMcpFixture REUSE_FROM UnitTestsAppDocumentFixture)
endif()

add_executable(UnitTests
	tst_lexicalanalyzertest.cpp
)

target_link_libraries(UnitTests PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTests REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTests PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTests  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests")

add_executable(UnitTestsImageScaling
	tst_imagescalingtest.cpp
)

target_link_libraries(UnitTestsImageScaling PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsImageScaling REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsImageScaling PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsImageScaling  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsImageScaling")

add_executable(UnitTestsImageOptimizer
	tst_imageoptimizertest.cpp
)

target_link_libraries(UnitTestsImageOptimizer PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsImageOptimizer REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsImageOptimizer PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsImageOptimizer  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsImageOptimizer")

add_executable(UnitTestsBitonalDocument
	tst_bitonaldocumenttest.cpp
)

target_link_libraries(UnitTestsBitonalDocument PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsBitonalDocument REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsBitonalDocument PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsBitonalDocument  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsBitonalDocument")

add_executable(UnitTestsJBIG2
	tst_jbig2test.cpp
)

target_link_libraries(UnitTestsJBIG2 PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsJBIG2 REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsJBIG2 PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2")

add_executable(UnitTestsJBIG2Files
	tst_jbig2filestest.cpp
)

target_link_libraries(UnitTestsJBIG2Files PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsJBIG2Files REUSE_FROM UnitTestsPchCore)

# The directory with the JBIG2 test files is not a part of the repository, because the files
# are covered by a copyright of their authors. The test is skipped, when the directory does
# not exist, and the environment variable PDF4QT_JBIG2_TEST_DIRECTORY overrides the location.
target_compile_definitions(UnitTestsJBIG2Files PRIVATE PDF4QT_JBIG2_TEST_DIRECTORY="${CMAKE_SOURCE_DIR}/jbig2test")

set_target_properties(UnitTestsJBIG2Files PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2Files  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2Files")

add_executable(UnitTestsCCITTFax
	tst_ccittfaxtest.cpp
)

target_link_libraries(UnitTestsCCITTFax PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsCCITTFax REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsCCITTFax PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsCCITTFax  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsCCITTFax")

add_executable(UnitTestsJBIG2Encoder
	tst_jbig2encodertest.cpp
)

target_link_libraries(UnitTestsJBIG2Encoder PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsJBIG2Encoder REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsJBIG2Encoder PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2Encoder  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2Encoder")

add_executable(UnitTestsJBIG2Segments
	tst_jbig2segmentstest.cpp
)

target_link_libraries(UnitTestsJBIG2Segments PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsJBIG2Segments REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsJBIG2Segments PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsJBIG2Segments  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsJBIG2Segments")

add_executable(UnitTestsFontEncoding
	tst_fontencodingtest.cpp
)

target_link_libraries(UnitTestsFontEncoding PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsFontEncoding REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsFontEncoding PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsFontEncoding  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFontEncoding")

add_executable(UnitTestsAuthorSettings
	tst_authorsettingstest.cpp
)

target_link_libraries(UnitTestsAuthorSettings PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsAuthorSettings REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsAuthorSettings PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsAuthorSettings  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAuthorSettings")

add_executable(UnitTestsContentRendering
	tst_contentrenderingtest.cpp
	contenttestdocuments.h
)

target_link_libraries(UnitTestsContentRendering PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentRendering REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentRendering PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentRendering  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentRendering")

add_executable(UnitTestsContentHelpers
	tst_contenthelperstest.cpp
)

target_link_libraries(UnitTestsContentHelpers PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentHelpers REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentHelpers PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentHelpers  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentHelpers")
set_tests_properties(UnitTestsContentHelpers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentProcessor
	tst_contentprocessortest.cpp
)

target_link_libraries(UnitTestsContentProcessor PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentProcessor REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentProcessor PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentProcessor  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentProcessor")
set_tests_properties(UnitTestsContentProcessor PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsStructureTree
	tst_structuretreetest.cpp
)

target_link_libraries(UnitTestsStructureTree PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsStructureTree REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsStructureTree PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsStructureTree  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsStructureTree")
set_tests_properties(UnitTestsStructureTree PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentOperations
	tst_contentoperationstest.cpp
)

target_link_libraries(UnitTestsContentOperations PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentOperations REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentOperations PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentOperations  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentOperations")
set_tests_properties(UnitTestsContentOperations PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentTree
	tst_contenttreetest.cpp
)

target_link_libraries(UnitTestsContentTree PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentTree REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentTree PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentTree  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentTree")
set_tests_properties(UnitTestsContentTree PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentTextLayout
	tst_contenttextlayouttest.cpp
)

target_link_libraries(UnitTestsContentTextLayout PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentTextLayout REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentTextLayout PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentTextLayout  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentTextLayout")
set_tests_properties(UnitTestsContentTextLayout PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentStructureModel
	tst_contentstructuremodeltest.cpp
)

target_link_libraries(UnitTestsContentStructureModel PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentStructureModel REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentStructureModel PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentStructureModel  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentStructureModel")
set_tests_properties(UnitTestsContentStructureModel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentCommands
	tst_contentcommandstest.cpp
)

target_link_libraries(UnitTestsContentCommands PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentCommands REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentCommands PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentCommands  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentCommands")
set_tests_properties(UnitTestsContentCommands PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsDocumentToolContent
	tst_documenttoolcontenttest.cpp
)

target_link_libraries(UnitTestsDocumentToolContent PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolContent REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsDocumentToolContent PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolContent  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolContent")
set_tests_properties(UnitTestsDocumentToolContent PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsDocumentToolPageNumbers
	tst_documenttoolpagenumberstest.cpp
)

target_link_libraries(UnitTestsDocumentToolPageNumbers PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolPageNumbers REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsDocumentToolPageNumbers PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolPageNumbers  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolPageNumbers")
set_tests_properties(UnitTestsDocumentToolPageNumbers PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsContentRoundTrip
	tst_contentroundtriptest.cpp
)

target_link_libraries(UnitTestsContentRoundTrip PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentRoundTrip REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentRoundTrip PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentRoundTrip  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentRoundTrip")
set_tests_properties(UnitTestsContentRoundTrip PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Edit Content, stage E1, package P13, the core: Align, Distribute, Match size (pdfcontentarrange.*)
add_executable(UnitTestsContentArrange
	tst_contentarrangetest.cpp
)

target_link_libraries(UnitTestsContentArrange PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentArrange REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentArrange PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentArrange  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentArrange")
set_tests_properties(UnitTestsContentArrange PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Edit Content, stage E1, package P10: the display queries of the core (pdfcontentdisplay.*)
add_executable(UnitTestsContentDisplay
	tst_contentdisplaytest.cpp
)

target_link_libraries(UnitTestsContentDisplay PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsContentDisplay REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsContentDisplay PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsContentDisplay  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsContentDisplay")
set_tests_properties(UnitTestsContentDisplay PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Edit Content, stage E2, the core: P21 the text - the model, the rewriting, typing, the
# fallback fonts and the commands (ContentText: tst_contenttexttest.cpp) and the widths of the 14 standard fonts
# from the AFM files of afm.qrc (StandardFontMetrics: tst_standardfontmetricstest.cpp); P23 the search
# (ContentSearch: tst_contentsearchtest.cpp); the fix package FX8 the text commands and the fallback fonts after
# the review R9 (ContentTextCommands: tst_contenttextcommandstest.cpp)
foreach(PDF4QT_CONTENT_CORE_TEST ContentText StandardFontMetrics ContentSearch ContentTextCommands)
    string(TOLOWER "${PDF4QT_CONTENT_CORE_TEST}" PDF4QT_CONTENT_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_CONTENT_CORE_TEST}
        tst_${PDF4QT_CONTENT_CORE_TEST_FILE}test.cpp
    )

    target_link_libraries(UnitTests${PDF4QT_CONTENT_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_CORE_TEST} REUSE_FROM UnitTestsPchCore)

    set_target_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_CONTENT_CORE_TEST}  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Edit Content, stage E3, the core, one program per package: P31 the shapes, the resize of
# a path, the commands of the paths and of the clipping (ContentShapes: tst_contentshapestest.cpp); P32 the snapping
# (ContentSnap: tst_contentsnaptest.cpp); P33 the images and the SVG files (ContentImages:
# tst_contentimagestest.cpp); P34 the operations with paths (ContentPathOperations:
# tst_contentpathoperationstest.cpp)
foreach(PDF4QT_CONTENT_CORE_TEST ContentShapes ContentSnap ContentImages ContentPathOperations)
    string(TOLOWER "${PDF4QT_CONTENT_CORE_TEST}" PDF4QT_CONTENT_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_CONTENT_CORE_TEST}
        tst_${PDF4QT_CONTENT_CORE_TEST_FILE}test.cpp
    )

    target_link_libraries(UnitTests${PDF4QT_CONTENT_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_CORE_TEST} REUSE_FROM UnitTestsPchCore)

    set_target_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_CONTENT_CORE_TEST}  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Edit Content, stage E4, the core, one program per package: P41 the color in any color space,
# the commands of the colors and of the print production (ContentColor: tst_contentcolortest.cpp); P42 the layers
# model, the writer of /OCProperties and the commands of the layers (ContentLayers: tst_contentlayerstest.cpp); P43
# the forms, the transparency groups, the patterns and the shadings (ContentGroups: tst_contentgroupstest.cpp).
# Stage E5: P51 the structure commands, the tagging of the content, the list of the structure
# types, the writer of the structure and of a name tree (ContentStructure: tst_contentstructuretest.cpp)
# Stage E6: P61a the tool for an assistant - the sections of the mode list, the rules of a script
# (ContentMcp: tst_contentmcptest.cpp); P62a the narrow way of a tool without a canvas to add content
# (ContentAppender: tst_contentappendertest.cpp)
foreach(PDF4QT_CONTENT_CORE_TEST ContentColor ContentLayers ContentGroups ContentStructure ContentMcp ContentAppender)
    string(TOLOWER "${PDF4QT_CONTENT_CORE_TEST}" PDF4QT_CONTENT_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_CONTENT_CORE_TEST}
        tst_${PDF4QT_CONTENT_CORE_TEST_FILE}test.cpp
    )

    target_link_libraries(UnitTests${PDF4QT_CONTENT_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_CORE_TEST} REUSE_FROM UnitTestsPchCore)

    set_target_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_CONTENT_CORE_TEST}  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Edit Content, stage E7, the core - a new text in an embedded subset of a font with TrueType
# outlines, one program and one source per package: the builder of the fonts of the tests (TrueTypeTestFonts:
# tst_truetypetestfontstest.cpp over truetypetestfonts.h and the families of contenttestfonts.h), P71a the subset of
# a font program (TrueTypeSubsetter: tst_truetypesubsettertest.cpp), P71b the font objects, the fonts of a session,
# the write of the document and the clipboard (ContentFontEmbedding: tst_contentfontembeddingtest.cpp)
foreach(PDF4QT_CONTENT_CORE_TEST TrueTypeTestFonts TrueTypeSubsetter ContentFontEmbedding)
    string(TOLOWER "${PDF4QT_CONTENT_CORE_TEST}" PDF4QT_CONTENT_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_CONTENT_CORE_TEST}
        tst_${PDF4QT_CONTENT_CORE_TEST_FILE}test.cpp
    )

    target_link_libraries(UnitTests${PDF4QT_CONTENT_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_CORE_TEST} REUSE_FROM UnitTestsPchCore)

    set_target_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_CONTENT_CORE_TEST}  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_CONTENT_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# The test base of the new transparency renderer (roadmap/transparency-renderer-speed.md, chapter 7): the reference
# compositor, the synthetic and the random pages and the catalog of the cases, shared by the tests of the renderer. The
# profiles of the pages are made by LittleCMS (its header is found by the target, or in the prefix of the library), the
# JPEG 2000 images with an opacity channel by OpenJPEG.
find_path(PDF4QT_LCMS2_INCLUDE_DIR lcms2.h)
add_library(UnitTestsRasterTestBase OBJECT
    rastertestcatalog.cpp
    rastertestcatalog.h
    rastertestdrawer.cpp
    rastertestdrawer.h
    rastertestpages.cpp
    rastertestpages.h
    rastertestreference.cpp
    rastertestreference.h
    rastertestrow.h
    rastertestscene.cpp
    rastertestscene.h
    rastertesttree.cpp
    rastertesttree.h
)
target_link_libraries(UnitTestsRasterTestBase PUBLIC Pdf4QtLibCore ${LCMS2_LIBRARIES} openjp2 Qt6::Core Qt6::Gui Qt6::Test)
target_include_directories(UnitTestsRasterTestBase PRIVATE $<$<BOOL:${PDF4QT_LCMS2_INCLUDE_DIR}>:${PDF4QT_LCMS2_INCLUDE_DIR}>)
set_target_properties(UnitTestsRasterTestBase PROPERTIES QT_EXCLUDE_FROM_TRANSLATION ON)
pdf4qt_target_precompile_headers(UnitTestsRasterTestBase REUSE_FROM UnitTestsPchCore)

# The benchmark measures only with PDF4QT_RASTER_BENCHMARK, ctest runs just its self-check
foreach(PDF4QT_RASTER_TEST IN ITEMS Color Compositor DecodedImage DefaultColorSpaces RasterBenchmark RasterColor RasterDrawList RasterImage RasterPattern RasterReference RasterScene RasterShading RasterShadingMesh RasterSink RasterSoftMask TileRenderer)
    string(TOLOWER ${PDF4QT_RASTER_TEST} PDF4QT_RASTER_TEST_FILE)
    add_executable(UnitTests${PDF4QT_RASTER_TEST} tst_${PDF4QT_RASTER_TEST_FILE}test.cpp)
    target_link_libraries(UnitTests${PDF4QT_RASTER_TEST} PRIVATE UnitTestsRasterTestBase Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    if(WIN32)
        target_link_libraries(UnitTests${PDF4QT_RASTER_TEST} PRIVATE Psapi)
    endif()
    if(PDF4QT_RASTER_TEST STREQUAL "RasterColor")
        target_link_libraries(UnitTests${PDF4QT_RASTER_TEST} PRIVATE ${LCMS2_LIBRARIES})
        target_include_directories(UnitTests${PDF4QT_RASTER_TEST} PRIVATE $<$<BOOL:${PDF4QT_LCMS2_INCLUDE_DIR}>:${PDF4QT_LCMS2_INCLUDE_DIR}>)
    endif()
    if(PDF4QT_RASTER_TEST MATCHES "^(Compositor|DecodedImage|RasterColor|RasterImage|RasterShading|RasterSink|RasterSoftMask|TileRenderer)$")
        target_link_libraries(UnitTests${PDF4QT_RASTER_TEST} PRIVATE Pdf4QtGraphicsKernel)
    endif()
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_RASTER_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_RASTER_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_RASTER_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_RASTER_TEST}")
    set_tests_properties(UnitTests${PDF4QT_RASTER_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# The compositing of PDFTransparencyRenderer pixel by pixel against ISO 32000-2, clause 11: the result of a group in
# its parent, the text group of 9.3.8, the soft masks of a soft-mask dictionary (FX30 of stage E4, R25-1, R25-2)
add_executable(UnitTestsTransparencyRenderer
    tst_transparencyrenderertest.cpp
)
target_link_libraries(UnitTestsTransparencyRenderer PRIVATE UnitTestsRasterTestBase Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsTransparencyRenderer REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsTransparencyRenderer PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsTransparencyRenderer "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTransparencyRenderer")
set_tests_properties(UnitTestsTransparencyRenderer PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Pages with computed colors drawn by QPainter, from the compiled page and by Blend2D; the hooks of the content processor;
# the minimal width and the dashes of the lines (PDFDeviceGeometry)
add_executable(UnitTestsPageDrawing
    tst_pagedrawingtest.cpp
)
target_link_libraries(UnitTestsPageDrawing PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsPageDrawing REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsPageDrawing PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPageDrawing "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageDrawing")
set_tests_properties(UnitTestsPageDrawing PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The paint engine of Blend2D used by a QPainter (pdfblpainter.*: BlendPaintEngine) and the helpers of the painters, the thin
# shapes and the dashes above all (pdfpainterutils.*: PainterUtils)
foreach(PDF4QT_PAINTER_TEST IN ITEMS BlendPaintEngine PainterUtils)
    string(TOLOWER ${PDF4QT_PAINTER_TEST} PDF4QT_PAINTER_TEST_FILE)
    add_executable(UnitTests${PDF4QT_PAINTER_TEST} tst_${PDF4QT_PAINTER_TEST_FILE}test.cpp)
    target_link_libraries(UnitTests${PDF4QT_PAINTER_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_PAINTER_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_PAINTER_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_PAINTER_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_PAINTER_TEST}")
    set_tests_properties(UnitTests${PDF4QT_PAINTER_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

add_executable(UnitTestsMeasure
	tst_measuretest.cpp
)

target_link_libraries(UnitTestsMeasure PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsMeasure REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsMeasure PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsMeasure  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMeasure")

# The rasterizer of the new transparency renderer (pdfrastercoverage.*): fills and strokes, clips
foreach(PDF4QT_RASTER_TEST IN ITEMS RasterClip RasterCoverage RasterResolver)
    string(TOLOWER ${PDF4QT_RASTER_TEST} PDF4QT_RASTER_TEST_FILE)
    add_executable(UnitTests${PDF4QT_RASTER_TEST} tst_${PDF4QT_RASTER_TEST_FILE}test.cpp)
    target_link_libraries(UnitTests${PDF4QT_RASTER_TEST} PRIVATE Pdf4QtLibCore Pdf4QtGraphicsKernel Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_RASTER_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_RASTER_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_RASTER_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_RASTER_TEST}")
    set_tests_properties(UnitTests${PDF4QT_RASTER_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# The mesh of the shadings is a private class of the library, so its source is compiled into the test too
target_sources(UnitTestsRasterShadingMesh PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtLibCore/sources/pdfrastershadingmesh.cpp)
target_include_directories(UnitTestsRasterShadingMesh PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtLibCore/sources)

# The normalization of outlines is a private class of the library, so its source is compiled into the test too
target_sources(UnitTestsRasterResolver PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtLibCore/sources/pdfrasterresolver.cpp)
target_include_directories(UnitTestsRasterResolver PRIVATE ${CMAKE_SOURCE_DIR}/Pdf4QtLibCore/sources)
# Clipper2 as a second oracle
target_link_libraries(UnitTestsRasterResolver PRIVATE Clipper2::Clipper2)

# Colors, images and shadings of the page view, the blend functions and the geometry of the shadings (step 0 of the new
# transparency renderer)
add_executable(UnitTestsColorsAndShadings
	tst_colorsandshadingstest.cpp
)

target_link_libraries(UnitTestsColorsAndShadings PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsColorsAndShadings REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsColorsAndShadings PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsColorsAndShadings "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsColorsAndShadings")
set_tests_properties(UnitTestsColorsAndShadings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The classes, which paint the shadings: colors, gradient, rasterizer of triangles, mesh
add_executable(UnitTestsShadingGradient
	tst_shadinggradienttest.cpp
)

target_link_libraries(UnitTestsShadingGradient PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Svg Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsShadingGradient REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsShadingGradient PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsShadingGradient "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsShadingGradient")
set_tests_properties(UnitTestsShadingGradient PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsPathBoolean
	tst_pathbooleantest.cpp
)

target_link_libraries(UnitTestsPathBoolean PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsPathBoolean REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsPathBoolean PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPathBoolean  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPathBoolean")

add_executable(UnitTestsFormFieldFormat
	tst_formfieldformattest.cpp
)

target_link_libraries(UnitTestsFormFieldFormat PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsFormFieldFormat REUSE_FROM UnitTestsPchCore)

set_target_properties(UnitTestsFormFieldFormat PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    LIBRARY_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_LIB_DIR}
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsFormFieldFormat  "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFormFieldFormat")

add_executable(UnitTestsTextLayout tst_textlayouttest.cpp)
target_link_libraries(UnitTestsTextLayout PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsTextLayout REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsTextLayout PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsTextLayout "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTextLayout")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAnnotationTools tst_annotationtoolstest.cpp)
    target_link_libraries(UnitTestsAnnotationTools PRIVATE Pdf4QtLibWidgets Pdf4QtLibFluent Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAnnotationTools REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsAnnotationTools PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAnnotationTools "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationTools")
    set_tests_properties(UnitTestsAnnotationTools PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsPageContentEditorTools tst_pagecontenteditortoolstest.cpp)
    target_link_libraries(UnitTestsPageContentEditorTools PRIVATE Pdf4QtLibWidgets Pdf4QtLibFluent Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsPageContentEditorTools REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsPageContentEditorTools PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsPageContentEditorTools "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPageContentEditorTools")
    set_tests_properties(UnitTestsPageContentEditorTools PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsDrawSpace tst_drawspacetest.cpp)
    target_link_libraries(UnitTestsDrawSpace PRIVATE Pdf4QtLibWidgets Pdf4QtLibFluent Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsDrawSpace REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsDrawSpace PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsDrawSpace "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDrawSpace")
    set_tests_properties(UnitTestsDrawSpace PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(UnitTestsSignatureBuilder tst_signaturebuildertest.cpp)
target_link_libraries(UnitTestsSignatureBuilder PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsSignatureBuilder REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsSignatureBuilder PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsSignatureBuilder "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSignatureBuilder")

add_executable(UnitTestsTimestamp tst_timestamptest.cpp)
target_link_libraries(UnitTestsTimestamp PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Network Qt6::Test OpenSSL::Crypto)
set_target_properties(UnitTestsTimestamp PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsTimestamp "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTimestamp")

add_executable(UnitTestsAnnotationManipulator tst_annotationmanipulatortest.cpp)
target_link_libraries(UnitTestsAnnotationManipulator PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsAnnotationManipulator REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsAnnotationManipulator PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsAnnotationManipulator "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationManipulator")
set_tests_properties(UnitTestsAnnotationManipulator PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAnnotationSelection tst_annotationselectiontest.cpp)
    target_link_libraries(UnitTestsAnnotationSelection PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAnnotationSelection REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsAnnotationSelection PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAnnotationSelection "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationSelection")
    set_tests_properties(UnitTestsAnnotationSelection PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    add_executable(UnitTestsFormFields tst_formfieldstest.cpp)
    target_link_libraries(UnitTestsFormFields PRIVATE Pdf4QtLibWidgets Pdf4QtLibFluent Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsFormFields REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsFormFields PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsFormFields "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFormFields")
    set_tests_properties(UnitTestsFormFields PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

add_executable(UnitTestsDocumentWriter tst_documentwritertest.cpp)
target_link_libraries(UnitTestsDocumentWriter PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentWriter REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentWriter PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentWriter "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentWriter")
set_tests_properties(UnitTestsDocumentWriter PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsPDFObject tst_pdfobjecttest.cpp)
target_link_libraries(UnitTestsPDFObject PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsPDFObject REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsPDFObject PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsPDFObject "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsPDFObject")

add_executable(UnitTestsScanPreparation tst_scanpreparationtest.cpp)
target_link_libraries(UnitTestsScanPreparation PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsScanPreparation REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsScanPreparation PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsScanPreparation "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsScanPreparation")
set_tests_properties(UnitTestsScanPreparation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsOCRWorkspace tst_ocrworkspacetest.cpp)
target_link_libraries(UnitTestsOCRWorkspace PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRWorkspace REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRWorkspace PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRWorkspace "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRWorkspace")
set_tests_properties(UnitTestsOCRWorkspace PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Recognize Text, stage O2: the apply planner and the run of the core tool (package APPLY)
add_executable(UnitTestsOCRApply tst_ocrapplytest.cpp)
target_link_libraries(UnitTestsOCRApply PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRApply REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRApply PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRApply "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRApply")
set_tests_properties(UnitTestsOCRApply PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Recognize Text, stage O4: the contracts of the core - the edits of the regions, of the page exceptions and of the
# perspective, the rule of the unsaved work, the work of a project file in the state, the confirmation of a lossy
# compression, the names of the project and export files (K11)
add_executable(UnitTestsOCRRegions tst_ocrregionstest.cpp)
target_link_libraries(UnitTestsOCRRegions PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRRegions REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRRegions PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRRegions "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRRegions")
set_tests_properties(UnitTestsOCRRegions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Recognize Text, stage O4: the export job of the core - the gate CopyContent, the facts of the scopes, the four
# formats with what the job neutralizes, the files of an export, a write error, a cancel (package EXPORT)
add_executable(UnitTestsOCRExport tst_ocrexporttest.cpp)
target_link_libraries(UnitTestsOCRExport PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRExport REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRExport PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRExport "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRExport")
set_tests_properties(UnitTestsOCRExport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Recognize Text, stage O4: the export in the page of the tool - the menu point Export, the toolbar button, the dialog
# with its facts, options and fields, the question of an existing file, Cancel, the done dialog, the deletion order
# (package EXPORT)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrExport tst_apptoolocrexporttest.cpp)
    target_link_libraries(UnitTestsAppToolOcrExport PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrExport REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrExport PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrExport "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrExport")
    set_tests_properties(UnitTestsAppToolOcrExport PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O4: the project job of the core - the save with the rule of the unsaved work and the gate
# CopyContent, every bound of an opened file (hostile files of the test), the match and the load (package PROJECT)
add_executable(UnitTestsOCRProject tst_ocrprojecttest.cpp)
target_link_libraries(UnitTestsOCRProject PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRProject REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRProject PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRProject "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRProject")
set_tests_properties(UnitTestsOCRProject PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Recognize Text, stage O4: the project of the application - the items of the menu Project, the save and the open with
# their questions (frames 106, 107, 109), the save of the leave (frame 111), deletion order (package PROJECT)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrProject tst_apptoolocrprojecttest.cpp)
    target_link_libraries(UnitTestsAppToolOcrProject PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrProject REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrProject PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrProject "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrProject")
    set_tests_properties(UnitTestsAppToolOcrProject PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O4: the regions on the canvas - the drawing, the hit provider, the selection, the modes of
# drawing, moving and resizing, the overlaps, the dialog of a region, the panel of the button Regions, the menu of a
# region, the accessible regions, deletion order (package REGIONS)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrRegions tst_apptoolocrregionstest.cpp)
    target_link_libraries(UnitTestsAppToolOcrRegions PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrRegions REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrRegions PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrRegions "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrRegions")
    set_tests_properties(UnitTestsAppToolOcrRegions PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O4: the lossy compression - the gate of the apply, the estimate, the preview of one image
# with its bounds, the confirmation (package OUTPUT)
add_executable(UnitTestsOCRCompression tst_ocrcompressiontest.cpp)
target_link_libraries(UnitTestsOCRCompression PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRCompression REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRCompression PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRCompression "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRCompression")
set_tests_properties(UnitTestsOCRCompression PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Recognize Text, stage O4: the settings of one page and the perspective - the items of the page row menu, the dialog
# "Page N settings" with its lists, the section "Perspective correction", the mode of the corners with the loupe,
# "Show the corrected image", the texts of the page rows, deletion order (package PAGESET)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrPageSettings tst_apptoolocrpagesettingstest.cpp)
    target_link_libraries(UnitTestsAppToolOcrPageSettings PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrPageSettings REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrPageSettings PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrPageSettings "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrPageSettings")
    set_tests_properties(UnitTestsAppToolOcrPageSettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O2: the page pass, the planning of a run, the run, the language list (package RUN)
add_executable(UnitTestsOCRRun tst_ocrruntest.cpp)
target_link_libraries(UnitTestsOCRRun PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRRun REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRRun PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRRun "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRRun")
set_tests_properties(UnitTestsOCRRun PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

add_executable(UnitTestsOCR tst_ocrtest.cpp)
target_link_libraries(UnitTestsOCR PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
target_compile_definitions(UnitTestsOCR PRIVATE PDF4QT_OCR_SOURCE_DATA_DIRECTORY="${PDF4QT_OCR_BUILD_DATA_DIR}")
if(PDF4QT_ENABLE_OCR)
    target_link_libraries(UnitTestsOCR PRIVATE Pdf4QtOcrTesseract)
    target_compile_definitions(UnitTestsOCR PRIVATE PDF4QT_OCR_TESSERACT)
endif()
set_target_properties(UnitTestsOCR PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
if(PDF4QT_OCR_REQUIRED)
    target_compile_definitions(UnitTestsOCR PRIVATE PDF4QT_OCR_TESTS_REQUIRED)
endif()
add_test(UnitTestsOCR "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCR")
set_tests_properties(UnitTestsOCR PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_OCR_DATA_DIRECTORY=${PDF4QT_OCR_BUILD_DATA_DIR}")

# Recognize Text, stage O3: the contracts of the review - the guard of an edit and the special edits, the cursor of
# the review with its counts and commands, the rules against an apply, a run and a new revision, and the points of
# the page the packages of the review stand on (the workspace, the menu "More", the slot of the review page)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsOCRReview tst_ocrreviewtest.cpp)
    target_link_libraries(UnitTestsOCRReview PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsOCRReview REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsOCRReview PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsOCRReview "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRReview")
    set_tests_properties(UnitTestsOCRReview PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O3: the tab Review - the lazy tree over the cursor, the list Show, the word card, the buttons
# and the keyboard, the items of More with their dialogs, the permission CopyContent, the deletion order
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrReview tst_apptoolocrreviewtest.cpp)
    target_link_libraries(UnitTestsAppToolOcrReview PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrReview REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrReview PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrReview "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrReview")
    set_tests_properties(UnitTestsAppToolOcrReview PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O3: the tab Find - the search over the scope, Find Next by the cursor of the review, Replace
# All with its confirmation as one undo step, the permission CopyContent, the deletion order
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrFind tst_apptoolocrfindtest.cpp)
    target_link_libraries(UnitTestsAppToolOcrFind PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrFind REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrFind PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrFind "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrFind")
    set_tests_properties(UnitTestsAppToolOcrFind PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O3: Recognize again - the question of a word or a line, the running card, the comparison
# with the choice, nothing found, the corrected pages compared one after another, the item of "More", deletion order
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrRerun tst_apptoolocrreruntest.cpp)
    target_link_libraries(UnitTestsAppToolOcrRerun PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrRerun REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrRerun PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrRerun "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrRerun")
    set_tests_properties(UnitTestsAppToolOcrRerun PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, stage O3: the words on the canvas - the pointer and the keys reaching the arbiter, the hit providers,
# the current word, the popup at the word, Edit box, Insert word after, Add text line, the menu items, the accessible
# words, deletion order
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrWords tst_apptoolocrwordstest.cpp)
    target_link_libraries(UnitTestsAppToolOcrWords PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrWords REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrWords PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrWords "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrWords")
    set_tests_properties(UnitTestsAppToolOcrWords PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Recognize Text, joint stage O5 + O6 + O8 (languages, Batch Recognize Text, Prepare Scanned Pages): the programs of
# the skeletons, each the home of one package of the stage. APPEND-ONLY: a package adds a program of its own after its
# marked line and edits no other line (packages written in parallel are merged by the coordinator)

# The batch in the core: its settings, the names of the outputs, the gates of the run without a review (package BATCHCORE)
add_executable(UnitTestsOCRBatch tst_ocrbatchtest.cpp)
target_link_libraries(UnitTestsOCRBatch PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsOCRBatch REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsOCRBatch PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRBatch "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRBatch")
set_tests_properties(UnitTestsOCRBatch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The session of Prepare Scanned Pages in the core: the stored defaults, the check of a plan, the core tool (package PREPCORE)
add_executable(UnitTestsScanPreparationSession tst_scanpreparationsessiontest.cpp)
target_link_libraries(UnitTestsScanPreparationSession PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsScanPreparationSession REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsScanPreparationSession PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsScanPreparationSession "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsScanPreparationSession")
set_tests_properties(UnitTestsScanPreparationSession PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The language manager in the core: its table without widgets, the entries of the runtime (package LANG). It downloads
# through a QNetworkAccessManager of the test (ocrlanguagestestnetwork.h). Core, Gui and Network: no donor of a
# precompiled header (as UnitTestsOCR); $<LINK_ONLY:Qt6::Network> would not hide QT_NETWORK_LIB (policy CMP0131).
add_executable(UnitTestsOCRLanguages tst_ocrlanguagestest.cpp)
target_link_libraries(UnitTestsOCRLanguages PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Network Qt6::Test)
set_target_properties(UnitTestsOCRLanguages PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsOCRLanguages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsOCRLanguages")
set_tests_properties(UnitTestsOCRLanguages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # The tab of Batch Recognize Text: the registration, the tab, the hooks of the shell over the job (package BATCHTAB)
    add_executable(UnitTestsAppToolOcrBatch tst_apptoolocrbatchtest.cpp)
    target_link_libraries(UnitTestsAppToolOcrBatch PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrBatch REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrBatch PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrBatch "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrBatch")
    set_tests_properties(UnitTestsAppToolOcrBatch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The page of Prepare Scanned Pages: the registration, the page, the hooks of the shell over the session (package PREPPAGE)
    add_executable(UnitTestsAppToolPrepareScans tst_apptoolpreparescanstest.cpp)
    target_link_libraries(UnitTestsAppToolPrepareScans PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolPrepareScans REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolPrepareScans PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolPrepareScans "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolPrepareScans")
    set_tests_properties(UnitTestsAppToolPrepareScans PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# ---- LANG
# Package LANG (the language manager). UnitTestsAppToolOcrLanguages: the dialog, its questions and its opener. The
# lifetime scenario ocrlanguages joins UnitTestsAppToolPagesLifetime, which is defined later in this file (added at the
# end of the directory). Both use a QNetworkAccessManager of the test (ocrlanguagestestnetwork.h); the donor of their
# precompiled header, UnitTestsAppDocumentFixture, has Network too (from Pdf4QtLibApp).
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolOcrLanguages tst_apptoolocrlanguagestest.cpp ocrlanguagestestnetwork.h)
    target_link_libraries(UnitTestsAppToolOcrLanguages PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrLanguages REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrLanguages PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrLanguages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrLanguages")
    set_tests_properties(UnitTestsAppToolOcrLanguages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    cmake_language(DEFER CALL target_sources UnitTestsAppToolPagesLifetime PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/apptoolpageslifetime_ocrlanguages.cpp")
    cmake_language(DEFER CALL target_link_libraries UnitTestsAppToolPagesLifetime PRIVATE Qt6::Network)
endif()
# ---- BATCHCORE
# ---- BATCHTAB
# ---- PREPCORE
# ---- PREPPAGE
# ---- PREPVIEWS
# The views of Prepare Scanned Pages alone against a scripted session: the table view, the result view, the question of
# the text layer and the result facts (package PREPVIEWS)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolPrepareViews tst_apptoolprepareviewstest.cpp prepareviewstestsession.h)
    target_link_libraries(UnitTestsAppToolPrepareViews PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolPrepareViews REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolPrepareViews PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolPrepareViews "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolPrepareViews")
    set_tests_properties(UnitTestsAppToolPrepareViews PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()
# ---- WIRE

# Test of the commands 'PdfTool encrypt' and 'PdfTool decrypt'
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_test(NAME PdfToolEncrypt
             COMMAND ${CMAKE_COMMAND} -DPDFTOOL=$<TARGET_FILE:PdfTool>
                                      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/PdfToolEncrypt
                                      -P ${CMAKE_CURRENT_SOURCE_DIR}/pdftoolencrypt.cmake)
    set_tests_properties(PdfToolEncrypt PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The command 'PdfTool optimize' is the tool Compress: its old options, the version of the input kept
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_test(NAME PdfToolOptimizeSmoke
             COMMAND ${CMAKE_COMMAND} -DPDFTOOL=$<TARGET_FILE:PdfTool>
                                      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/PdfToolOptimizeSmoke
                                      -P ${CMAKE_CURRENT_SOURCE_DIR}/pdftooloptimizesmoke.cmake)
    set_tests_properties(PdfToolOptimizeSmoke PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Smoke test of the command 'PdfTool ocr' with the Tesseract engine and the built-in models
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY AND PDF4QT_ENABLE_OCR)
    if(PDF4QT_OCR_REQUIRED)
        set(PDF4QT_OCR_SMOKE_REQUIRED ON)
    else()
        set(PDF4QT_OCR_SMOKE_REQUIRED OFF)
    endif()
    add_test(NAME PdfToolOcrSmoke
             COMMAND ${CMAKE_COMMAND} -DPDFTOOL=$<TARGET_FILE:PdfTool>
                                      -DWORK_DIR=${CMAKE_CURRENT_BINARY_DIR}/PdfToolOcrSmoke
                                      -DOCR_REQUIRED=${PDF4QT_OCR_SMOKE_REQUIRED}
                                      -P ${CMAKE_CURRENT_SOURCE_DIR}/pdftoolocrsmoke.cmake)
    set_tests_properties(PdfToolOcrSmoke PROPERTIES
                         ENVIRONMENT "QT_QPA_PLATFORM=offscreen;PDF4QT_OCR_DATA_DIRECTORY=${PDF4QT_OCR_BUILD_DATA_DIR}"
                         SKIP_REGULAR_EXPRESSION "PDF4QT_OCR_SKIP")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsSignatureAppearance tst_signatureappearancetest.cpp)
    target_link_libraries(UnitTestsSignatureAppearance PRIVATE Pdf4QtLibWidgets Pdf4QtLibCore Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsSignatureAppearance REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsSignatureAppearance PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSignatureAppearance "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSignatureAppearance")
    set_tests_properties(UnitTestsSignatureAppearance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # The overlay and the views of Compare (step 7c of phase 2, plan 4.9, package P6; defined after the
    # fixtures of the application, whose precompiled header it reuses)
    set(PDF4QT_DIFF_OVERLAY_TEST ON)
endif()

# The shared libraries must not export the symbols of the statically linked dependencies,
# which would interpose the system libraries (issue #436)
if(PDF4QT_LINUX)
    set(PDF4QT_EXPORT_CHECK_FILES "")
    foreach(PDF4QT_EXPORT_CHECK_TARGET IN ITEMS Pdf4QtLibCore Pdf4QtLibWidgets Pdf4QtLibFluent Pdf4QtLibMcp
                                                Pdf4QtLibApp Pdf4QtSpeech Pdf4QtScanner Pdf4QtOcrTesseract)
        if(TARGET ${PDF4QT_EXPORT_CHECK_TARGET})
            list(APPEND PDF4QT_EXPORT_CHECK_FILES $<TARGET_FILE:${PDF4QT_EXPORT_CHECK_TARGET}>)
        endif()
    endforeach()
    list(JOIN PDF4QT_EXPORT_CHECK_FILES "$<SEMICOLON>" PDF4QT_EXPORT_CHECK_FILES)
    add_test(NAME ExportedSymbols
             COMMAND ${CMAKE_COMMAND} -DNM=${CMAKE_NM} -DFILES=${PDF4QT_EXPORT_CHECK_FILES}
                                      -P ${CMAKE_SOURCE_DIR}/cmake/CheckExportedSymbols.cmake)
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # The pages of the gallery (the object library of the gallery) are linked into the
    # test, which checks them for leaks of the palette
    add_executable(UnitTestsWidgetStyle
        tst_widgetstyletest.cpp
    )
    target_link_libraries(UnitTestsWidgetStyle PRIVATE Pdf4QtFluentGalleryPages Pdf4QtLibFluent Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsWidgetStyle REUSE_FROM UnitTestsPchWidgets)
    # The platform theme of the test (colorschemetesttheme.h) needs the private headers of QtGui
    find_package(Qt6 QUIET COMPONENTS GuiPrivate)
    if(TARGET Qt6::GuiPrivate)
        target_link_libraries(UnitTestsWidgetStyle PRIVATE Qt6::GuiPrivate)
        target_compile_definitions(UnitTestsWidgetStyle PRIVATE PDF4QT_TEST_PLATFORM_THEME)
    endif()
    set_target_properties(UnitTestsWidgetStyle PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsWidgetStyle "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsWidgetStyle")
    set_tests_properties(UnitTestsWidgetStyle PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Components of the design: PDFComponentPainter, the bases of the rows and of
    # the cards and the widgets of the components; the pages of the gallery draw
    # every variant of the components
    add_executable(UnitTestsFluentComponents
        tst_fluentcomponentstest.cpp
    )
    target_link_libraries(UnitTestsFluentComponents PRIVATE Pdf4QtFluentGalleryPages Pdf4QtLibFluent Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsFluentComponents REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsFluentComponents PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsFluentComponents "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFluentComponents")
    set_tests_properties(UnitTestsFluentComponents PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Deferred deletion at one place (step A): PDFDeferredDeletion::retire, the notifier, the
    # connection scope, the logical owner, the tokens, the event gate and the detector. The
    # precompiled header is the one of UnitTestsFluentLifetime (its donor UnitTestsPchWidgets:
    # the lifetime test exists only with the private headers of QtCore)
    add_executable(UnitTestsDeferredDeletion
        tst_deferreddeletiontest.cpp
    )
    target_link_libraries(UnitTestsDeferredDeletion PRIVATE Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsDeferredDeletion REUSE_FROM UnitTestsPchWidgets)
    set_target_properties(UnitTestsDeferredDeletion PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsDeferredDeletion "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDeferredDeletion")
    set_tests_properties(UnitTestsDeferredDeletion PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Destruction of every widget of every page of the gallery in every order and
    # situation (child first, parent first, from its own signal, with an open popup,
    # models, delegates and views of item views). Objects are tracked by the hooks
    # of QtCore (private API), so a double destruction, an event or a signal of
    # a destroyed object, a leaked object and a connection left on a long-lived
    # object are found also in a Release build. The test is built only, when the
    # private headers of QtCore are installed (Debian / Ubuntu: qt6-base-private-dev).
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        # List of the classes of Pdf4QtLibFluent with meta objects: the test checks,
        # that each of them has a sample on a page of the gallery
        file(GLOB PDF4QT_FLUENT_LIBRARY_SOURCES CONFIGURE_DEPENDS
            "${CMAKE_SOURCE_DIR}/Pdf4QtLibFluent/sources/*.h"
            "${CMAKE_SOURCE_DIR}/Pdf4QtLibFluent/sources/*.cpp")
        set(PDF4QT_FLUENT_CLASSES_HEADER "${CMAKE_CURRENT_BINARY_DIR}/fluentlifetime/fluentlifetimeclasses.h")
        add_custom_command(
            OUTPUT "${PDF4QT_FLUENT_CLASSES_HEADER}"
            COMMAND ${CMAKE_COMMAND} "-DSOURCE_DIR=${CMAKE_SOURCE_DIR}/Pdf4QtLibFluent/sources" "-DOUTPUT=${PDF4QT_FLUENT_CLASSES_HEADER}" -P "${CMAKE_CURRENT_SOURCE_DIR}/fluentclasses.cmake"
            DEPENDS "${CMAKE_CURRENT_SOURCE_DIR}/fluentclasses.cmake" ${PDF4QT_FLUENT_LIBRARY_SOURCES}
            COMMENT "Listing the classes of Pdf4QtLibFluent"
            VERBATIM
        )

        add_executable(UnitTestsFluentLifetime
            tst_fluentlifetimetest.cpp
            "${PDF4QT_FLUENT_CLASSES_HEADER}"
        )
        set_source_files_properties("${PDF4QT_FLUENT_CLASSES_HEADER}" PROPERTIES GENERATED ON SKIP_AUTOMOC ON)
        target_include_directories(UnitTestsFluentLifetime PRIVATE "${CMAKE_CURRENT_BINARY_DIR}/fluentlifetime")
        target_link_libraries(UnitTestsFluentLifetime PRIVATE Pdf4QtFluentGalleryPages Pdf4QtLibFluent Qt6::Widgets Qt6::Test Qt6::CorePrivate)
        pdf4qt_target_precompile_headers(UnitTestsFluentLifetime REUSE_FROM UnitTestsPchWidgets)
        set_target_properties(UnitTestsFluentLifetime PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTestsFluentLifetime "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsFluentLifetime")
        set_tests_properties(UnitTestsFluentLifetime PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    else()
        message(STATUS "UnitTestsFluentLifetime is not built: the private headers of QtCore (Qt6::CorePrivate) are not installed")
    endif()
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # Storage of the new application: SQLite in WAL, more
    # processes (the test starts itself), notifier, migrations, damaged / read-only /
    # newer files, portable memory database, settings. The test never links SQLite
    # itself - a second copy of SQLite in one process breaks the locks of the file.
    add_executable(UnitTestsAppStorage
        tst_appstoragetest.cpp
    )
    target_link_libraries(UnitTestsAppStorage PRIVATE Pdf4QtLibApp Qt6::Core Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppStorage REUSE_FROM UnitTestsMcpTestClient)
    set_target_properties(UnitTestsAppStorage PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppStorage "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppStorage")

    # Core of the new application: command line, forwarding to a running instance,
    # logs, command registry, application context and the executable PDF4QT
    add_executable(UnitTestsAppCore
        tst_appcoretest.cpp
    )
    target_link_libraries(UnitTestsAppCore PRIVATE Pdf4QtLibApp Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppCore REUSE_FROM UnitTestsAppDocumentFixture)
    add_dependencies(UnitTestsAppCore Pdf4QtApp)
    set_target_properties(UnitTestsAppCore PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppCore "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppCore")
    set_tests_properties(UnitTestsAppCore PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Window shell of the new application: routes, route table, history, navigator,
    # Page Not Found, tabs, sidebar, banners, hit test of the frameless window
    add_executable(UnitTestsAppNavigation
        tst_appnavigationtest.cpp
    )
    target_link_libraries(UnitTestsAppNavigation PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppNavigation REUSE_FROM UnitTestsAppDocumentFixture)
    find_package(Qt6 QUIET COMPONENTS GuiPrivate)
    if(TARGET Qt6::GuiPrivate)
        target_link_libraries(UnitTestsAppNavigation PRIVATE Qt6::GuiPrivate)
        target_compile_definitions(UnitTestsAppNavigation PRIVATE PDF4QT_TEST_PLATFORM_THEME)
    endif()
    set_target_properties(UnitTestsAppNavigation PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppNavigation "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppNavigation")
    set_tests_properties(UnitTestsAppNavigation PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Data and services of step 2 of the new application: static tool catalog of the
    # core, repositories of the recent files / folders / pinned locations / workspaces /
    # tools, thumbnailer and folder information (the test starts itself as a second
    # process; it never links SQLite itself)
    add_executable(UnitTestsAppData
        tst_appdatatest.cpp
    )
    target_link_libraries(UnitTestsAppData PRIVATE Pdf4QtLibApp Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppData REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppData PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppData "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppData")
    set_tests_properties(UnitTestsAppData PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # Pages About, Support and Sponsor of the new application (step 2): routes,
    # build information, third-party libraries, video catalog, For you, geometry
    # and pixels against Figma, deletion of the pages
    add_executable(UnitTestsAppInfoPages
        tst_appinfopagestest.cpp
    )
    target_link_libraries(UnitTestsAppInfoPages PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppInfoPages REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppInfoPages PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppInfoPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppInfoPages")
    set_tests_properties(UnitTestsAppInfoPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # Content of the new application (step 2): What's New files, catalog and the
    # bundled files against RELEASES.txt, the update check against a loopback
    # HTTP server, What's New pages, the Markdown parser and view, the manual /help
    add_executable(UnitTestsAppContent
        tst_appcontenttest.cpp
    )
    target_link_libraries(UnitTestsAppContent PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppContent REUSE_FROM UnitTestsAppDocumentFixture)
    target_compile_definitions(UnitTestsAppContent PRIVATE PDF4QT_SOURCE_DIRECTORY="${CMAKE_SOURCE_DIR}")
    set_target_properties(UnitTestsAppContent PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppContent "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppContent")
    set_tests_properties(UnitTestsAppContent PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # Global search of the new application (step 2): the matching of the core, the
    # engine and its providers, the page /search and the popup of the field
    add_executable(UnitTestsAppSearch
        tst_appsearchtest.cpp
    )
    target_link_libraries(UnitTestsAppSearch PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppSearch REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppSearch PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppSearch "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppSearch")
    set_tests_properties(UnitTestsAppSearch PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # Pages Home, Open and Recent of the new application (step 2): data of the
    # repositories, menus, dialogs of workspaces and of the history, drop of files,
    # thumbnails, notifications, geometry and pixels against Figma, lifetime
    add_executable(UnitTestsAppHome
        tst_apphometest.cpp
    )
    target_link_libraries(UnitTestsAppHome PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppHome REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppHome PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppHome "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppHome")
    set_tests_properties(UnitTestsAppHome PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The document tab (step 3 of the new application): one executable per package,
# all of them use the shared fixture appdocumentfixture (context with a memory
# database, the real window, the sample PDFs made by PDFDocumentBuilder)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    foreach(PDF4QT_DOCUMENT_TEST
            AppDocument
            AppDocumentView
            AppDocumentPanels
            AppDocumentSearch
            AppDocumentFile
            AppDocumentProperties
            AppSession
            AppToolView)
        string(TOLOWER "${PDF4QT_DOCUMENT_TEST}" PDF4QT_DOCUMENT_TEST_FILE)
        add_executable(UnitTests${PDF4QT_DOCUMENT_TEST}
            tst_${PDF4QT_DOCUMENT_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_DOCUMENT_TEST} PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_DOCUMENT_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_DOCUMENT_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_DOCUMENT_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_DOCUMENT_TEST}")
        set_tests_properties(UnitTests${PDF4QT_DOCUMENT_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Package E prints by QPrinter (printers of the test write PDF files)
    target_link_libraries(UnitTestsAppDocumentFile PRIVATE Qt6::PrintSupport)
endif()

# Annotations, Insert, Notes / Outline editing and form filling (step 4 of the new
# application): one executable per package of wave 1, all with the shared fixture
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    foreach(PDF4QT_ANNOTATION_TEST
            AppAnnotate
            AppAnnotationEdit
            AppNotesOutline
            AppForms)
        string(TOLOWER "${PDF4QT_ANNOTATION_TEST}" PDF4QT_ANNOTATION_TEST_FILE)
        add_executable(UnitTests${PDF4QT_ANNOTATION_TEST}
            tst_${PDF4QT_ANNOTATION_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_ANNOTATION_TEST} PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_ANNOTATION_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_ANNOTATION_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_ANNOTATION_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_ANNOTATION_TEST}")
        set_tests_properties(UnitTests${PDF4QT_ANNOTATION_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Generic lifetime test of step 4: the tab / window deleted from every signal of
    # the application in the scenarios of the user. It follows the emissions on the
    # stack by the signal spy callbacks of QtCore (private headers, as
    # UnitTestsFluentLifetime), so it is built only when they are installed.
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        add_executable(UnitTestsAppAnnotationLifetime
            tst_appannotationlifetimetest.cpp
        )
        pdf4qt_target_precompile_headers(UnitTestsAppAnnotationLifetime REUSE_FROM UnitTestsAppDocumentFixture)
        target_link_libraries(UnitTestsAppAnnotationLifetime PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test Qt6::CorePrivate)
        set_target_properties(UnitTestsAppAnnotationLifetime PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTestsAppAnnotationLifetime "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppAnnotationLifetime")
        set_tests_properties(UnitTestsAppAnnotationLifetime PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    else()
        message(STATUS "UnitTestsAppAnnotationLifetime is not built: the private headers of QtCore (Qt6::CorePrivate) are not installed")
    endif()
endif()

# Settings (step 5 of the new application): wave 0 and package A in
# UnitTestsAppSettings, one executable per package of wave 1, all with the fixture
# appsettingsfixture (the fixture of the document tab with the Settings helpers)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    foreach(PDF4QT_SETTINGS_TEST
            AppSettings
            AppSettingsRendering
            AppSettingsEditing
            AppSettingsShortcuts
            AppSettingsLifetime)
        string(TOLOWER "${PDF4QT_SETTINGS_TEST}" PDF4QT_SETTINGS_TEST_FILE)
        add_executable(UnitTests${PDF4QT_SETTINGS_TEST}
            tst_${PDF4QT_SETTINGS_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_SETTINGS_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppSettingsFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_SETTINGS_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_SETTINGS_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_SETTINGS_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_SETTINGS_TEST}")
        set_tests_properties(UnitTests${PDF4QT_SETTINGS_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
    # Check 9 of the lifetime victims (lifetimevictimcheck.h) reads the senders of a
    # retired object from the private part of QObject, when the headers are installed
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        target_link_libraries(UnitTestsAppSettingsLifetime PRIVATE Qt6::CorePrivate)
    endif()
endif()

# The Tools catalog (step 6 of the new application): wave 0 and package A in
# UnitTestsAppTools, package B in UnitTestsAppToolCollections, package C in
# UnitTestsAppToolsPanel, all with the fixture apptoolsfixture (the fixture of the
# document tab with the helpers of the tools)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    foreach(PDF4QT_TOOLS_TEST
            AppTools
            AppToolCollections
            AppToolsPanel
            AppToolsLifetime)
        string(TOLOWER "${PDF4QT_TOOLS_TEST}" PDF4QT_TOOLS_TEST_FILE)
        add_executable(UnitTests${PDF4QT_TOOLS_TEST}
            tst_${PDF4QT_TOOLS_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_TOOLS_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_TOOLS_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_TOOLS_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_TOOLS_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_TOOLS_TEST}")
        set_tests_properties(UnitTests${PDF4QT_TOOLS_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
    # scrollBarsBesideContent opens every tool, also the tools with an own tab
    target_link_libraries(UnitTestsAppToolsPanel PRIVATE UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture)
    # Check 9 of the lifetime victims (lifetimevictimcheck.h), as UnitTestsAppSettingsLifetime
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        target_link_libraries(UnitTestsAppToolsLifetime PRIVATE Qt6::CorePrivate)
    endif()
endif()

# The shell of the tools of phase 2: the runner, the parameter model, the result dialog
# and the result writer on the test tool, with the fixture apptoolshellfixture
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppToolShell
        tst_apptoolshelltest.cpp
    )
    target_link_libraries(UnitTestsAppToolShell PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolShell REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolShell PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolShell "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolShell")
    set_tests_properties(UnitTestsAppToolShell PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The hooks of a tool with its own model and canvas (Edit Content, stage E1): the own undo target, the routed
    # commands of the document, the save question, the buttons of the panel builder, the priority of the labels of
    # the toolbar and the image filter of the file dialogs; the precompiled header of the root fixture
    add_executable(UnitTestsAppToolHooks
        tst_apptoolhookstest.cpp
    )
    target_link_libraries(UnitTestsAppToolHooks PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolHooks REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolHooks PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolHooks "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolHooks")
    set_tests_properties(UnitTestsAppToolHooks PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The dialog Keyboard shortcuts: the list of the shortcuts of a document and of a tool against the real keys, the
    # dialog and its buttons; the precompiled header of the root fixture
    add_executable(UnitTestsAppShortcuts
        tst_appshortcutstest.cpp
    )
    target_link_libraries(UnitTestsAppShortcuts PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppShortcuts REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppShortcuts PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppShortcuts "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppShortcuts")
    set_tests_properties(UnitTestsAppShortcuts PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Edit Content, stage E1: the real code of the skeleton (AppToolContentSkeleton) and one program
    # per package - P11 the canvas (AppToolContentCanvas), P12 the tabs (AppToolContentPanels), P13 the cards
    # (AppToolContentCards), P14 the GUI of the tool (AppToolContent); the precompiled header of the root fixture
    foreach(PDF4QT_CONTENT_APP_TEST AppToolContentSkeleton AppToolContentCanvas AppToolContentPanels AppToolContentCards AppToolContent)
        string(TOLOWER "${PDF4QT_CONTENT_APP_TEST}" PDF4QT_CONTENT_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_CONTENT_APP_TEST}
            tst_${PDF4QT_CONTENT_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_CONTENT_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_CONTENT_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Edit Content, stage E2: one program per package of the GUI - P22 the text on the canvas
    # (AppToolContentText: tst_apptoolcontenttexttest.cpp), P23 the clipboard and Find and Replace
    # (AppToolContentClipboard: tst_apptoolcontentclipboardtest.cpp); the precompiled header of the root fixture
    foreach(PDF4QT_CONTENT_APP_TEST AppToolContentText AppToolContentClipboard)
        string(TOLOWER "${PDF4QT_CONTENT_APP_TEST}" PDF4QT_CONTENT_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_CONTENT_APP_TEST}
            tst_${PDF4QT_CONTENT_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_CONTENT_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_CONTENT_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Edit Content, stage E3: one program per package of the GUI - P31 the shape tools, the
    # node editing, the clipping and the card of the nodes (AppToolContentShapes: tst_apptoolcontentshapestest.cpp),
    # P32 the grid, the guides, the rulers and the snapping (AppToolContentGrid: tst_apptoolcontentgridtest.cpp),
    # P33 the image tools and cards (AppToolContentImages: tst_apptoolcontentimagestest.cpp), P34 the eyedropper and
    # the operations with paths (AppToolContentPaths: tst_apptoolcontentpathstest.cpp); the precompiled header of
    # the root fixture
    foreach(PDF4QT_CONTENT_APP_TEST AppToolContentShapes AppToolContentGrid AppToolContentImages AppToolContentPaths)
        string(TOLOWER "${PDF4QT_CONTENT_APP_TEST}" PDF4QT_CONTENT_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_CONTENT_APP_TEST}
            tst_${PDF4QT_CONTENT_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_CONTENT_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_CONTENT_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Edit Content, stage E4: one program per package of the GUI - P41 the card Fill and
    # stroke of every color space and the card Print production (AppToolContentColor:
    # tst_apptoolcontentcolortest.cpp), P42 the tab Layers and the cards of the layers (AppToolContentLayers:
    # tst_apptoolcontentlayerstest.cpp), P43 the isolation, the cards of the forms, the groups, the shadings and the
    # tiling patterns (AppToolContentGroups: tst_apptoolcontentgroupstest.cpp), the card and the tool of the shadings
    # (AppToolContentShading: tst_apptoolcontentshadingtest.cpp); the precompiled header of the root fixture.
    # Stage E5: P52a the tab Structure (AppToolContentStructure: tst_apptoolcontentstructuretest.cpp), P52b the cards
    # of the tags and the reading order on the canvas (AppToolContentTag: tst_apptoolcontenttagtest.cpp) - two
    # programs, one source each, so that the two packages never build each other's source
    # Stage E6, one program and one source per package: P62b the performance pass (AppToolContentPerformance:
    # tst_apptoolcontentperformancetest.cpp), P62c the accessibility pass (AppToolContentAccessibility:
    # tst_apptoolcontentaccessibilitytest.cpp), P62d the help, F1 and What's New (AppToolContentHelp:
    # tst_apptoolcontenthelptest.cpp)
    # Stage E6.5: the objects of the page as accessible children of the canvas (AppToolContentAccessibleObjects:
    # tst_apptoolcontentaccessibleobjectstest.cpp)
    # Stage E7, P71c: the card Text and the texts of the tool with the embedded fonts (AppToolContentFonts:
    # tst_apptoolcontentfontstest.cpp)
    foreach(PDF4QT_CONTENT_APP_TEST AppToolContentColor AppToolContentLayers AppToolContentGroups AppToolContentShading AppToolContentStructure AppToolContentTag
            AppToolContentPerformance AppToolContentAccessibility AppToolContentHelp AppToolContentAccessibleObjects AppToolContentFonts)
        string(TOLOWER "${PDF4QT_CONTENT_APP_TEST}" PDF4QT_CONTENT_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_CONTENT_APP_TEST}
            tst_${PDF4QT_CONTENT_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_CONTENT_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_CONTENT_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_CONTENT_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_CONTENT_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_CONTENT_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Add Page Numbers, P83: the help topic of the tool, F1 and What's New (UnitTestsAppToolPageNumbersHelp:
    # tst_apptoolpagenumbershelptest.cpp; the fixtures of the tools, as AppToolContentHelp)
    add_executable(UnitTestsAppToolPageNumbersHelp
        tst_apptoolpagenumbershelptest.cpp
    )
    target_link_libraries(UnitTestsAppToolPageNumbersHelp PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolPageNumbersHelp REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolPageNumbersHelp PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolPageNumbersHelp "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolPageNumbersHelp")
    set_tests_properties(UnitTestsAppToolPageNumbersHelp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Recognize Text (OCR), stage O1: the skeleton of the page of the tool - its parts,
    # the phases and the confirm button, the hidden controls, the contribution points, the arbiter of the canvas, the
    # registration by the developer mode, the leave hooks and the lifetime with a real job (UnitTestsAppToolOcr:
    # tst_apptoolocrtest.cpp; the fixtures of the tools). The OCR blocks of this file are APPEND-ONLY: a package of a
    # later stage adds its own program after them (or its scenario file to the list of the lifetime program) and edits
    # no other line (packages written in parallel are merged by the coordinator)
    add_executable(UnitTestsAppToolOcr
        tst_apptoolocrtest.cpp
    )
    target_link_libraries(UnitTestsAppToolOcr PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcr REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcr PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcr "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcr")
    set_tests_properties(UnitTestsAppToolOcr PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Recognize Text, O2 package CANVAS: the images of the canvas (PDFOCRCanvasImages), the canvas of the tool with its
    # views, zoom and word marks, the View menu, the deletion order (UnitTestsAppToolOcrCanvas: tst_apptoolocrcanvastest.cpp)
    add_executable(UnitTestsAppToolOcrCanvas
        tst_apptoolocrcanvastest.cpp
    )
    target_link_libraries(UnitTestsAppToolOcrCanvas PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrCanvas REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrCanvas PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrCanvas "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrCanvas")
    set_tests_properties(UnitTestsAppToolOcrCanvas PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Recognize Text, O2 package LIST: the rows of the page list, the page selection with Check Pages and the chips, the
    # row menu, the 2 000 page bound, the deletion order (UnitTestsAppToolOcrPages: tst_apptoolocrpagestest.cpp)
    add_executable(UnitTestsAppToolOcrPages
        tst_apptoolocrpagestest.cpp
    )
    target_link_libraries(UnitTestsAppToolOcrPages PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrPages REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrPages PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrPages")
    set_tests_properties(UnitTestsAppToolOcrPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Recognize Text, O2 package PANEL: the Settings tab (Recognition, Image, Output), the profiles, the languages
    # panel, the card of the phase, the deletion order (UnitTestsAppToolOcrSettings: tst_apptoolocrsettingstest.cpp)
    add_executable(UnitTestsAppToolOcrSettings
        tst_apptoolocrsettingstest.cpp
    )
    target_link_libraries(UnitTestsAppToolOcrSettings PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrSettings REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrSettings PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrSettings "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrSettings")
    set_tests_properties(UnitTestsAppToolOcrSettings PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Stage O7, package HELP: the help pages of the three OCR tools and of the language manager against the code, F1 and
    # What's New (UnitTestsAppToolOcrHelp: tst_apptoolocrhelptest.cpp; reads the texts of the sources of the tools)
    add_executable(UnitTestsAppToolOcrHelp
        tst_apptoolocrhelptest.cpp
    )
    target_compile_definitions(UnitTestsAppToolOcrHelp PRIVATE PDF4QT_SOURCE_DIRECTORY="${CMAKE_SOURCE_DIR}")
    target_link_libraries(UnitTestsAppToolOcrHelp PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrHelp REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrHelp PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrHelp "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrHelp")
    set_tests_properties(UnitTestsAppToolOcrHelp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Stage O7, package A11Y: what a screen reader reads of Recognize Text, Batch Recognize Text, Prepare Scanned Pages
    # and the language manager, the order of the focus and the announcements (UnitTestsAppToolOcrAccessibility:
    # tst_apptoolocraccessibilitytest.cpp; the network of the language tests, never a real one)
    add_executable(UnitTestsAppToolOcrAccessibility
        tst_apptoolocraccessibilitytest.cpp
        ocraccessibilityclient.h
        ocrbatchscriptedjob.h
        ocrlanguagestestnetwork.h
    )
    target_link_libraries(UnitTestsAppToolOcrAccessibility PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrAccessibility REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrAccessibility PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrAccessibility "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrAccessibility")
    set_tests_properties(UnitTestsAppToolOcrAccessibility PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Stage O7, package PERF: the times of the three OCR tools over 2 000 pages, 10 000 files and 4 500 pages
    # (UnitTestsAppToolOcrPerformance: tst_apptoolocrperformancetest.cpp; skipped without PDF4QT_OCR_MEASURE=<file>)
    add_executable(UnitTestsAppToolOcrPerformance
        tst_apptoolocrperformancetest.cpp
        ocrbatchscriptedjob.h
    )
    target_link_libraries(UnitTestsAppToolOcrPerformance PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOcrPerformance REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOcrPerformance PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOcrPerformance "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOcrPerformance")
    set_tests_properties(UnitTestsAppToolOcrPerformance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The generic lifetime test of the tools in a document tab: the scenarios of the test
    # tool, the next waves add the scenarios of their tools (step 3a of phase 2: each package
    # in its own file apptoolpageslifetime_<package>.cpp)
    add_executable(UnitTestsAppToolPagesLifetime
        tst_apptoolpageslifetimetest.cpp
        apptoolpageslifetime.h
        apptoolpageslifetime_split.cpp
        apptoolpageslifetime_geometry.cpp
        apptoolpageslifetime_insert.cpp
        apptoolpageslifetime_images.cpp
        apptoolpageslifetime_manage.cpp
        apptoolpageslifetime_export.cpp
        apptoolpageslifetime_optimizeimages.cpp
        apptoolpageslifetime_bitonal.cpp
        apptoolpageslifetime_audiobook.cpp
        apptoolpageslifetime_encryption.cpp
        apptoolpageslifetime_certificate.cpp
        apptoolpageslifetime_signature.cpp
        apptoolpageslifetime_redact.cpp
        apptoolpageslifetime_review_a.cpp
        apptoolpageslifetime_review_b.cpp
        apptoolpageslifetime_review_c_compare.cpp
        apptoolpageslifetime_review_c_measure.cpp
        apptoolpageslifetime_content.cpp
        apptoolpageslifetime_content_canvas.cpp
        apptoolpageslifetime_content_panels.cpp
        apptoolpageslifetime_content_cards.cpp
        apptoolpageslifetime_content_text.cpp
        apptoolpageslifetime_content_find.cpp
        apptoolpageslifetime_content_shapes.cpp
        apptoolpageslifetime_content_grid.cpp
        apptoolpageslifetime_content_images.cpp
        apptoolpageslifetime_content_paths.cpp
        apptoolpageslifetime_content_color.cpp
        apptoolpageslifetime_content_layers.cpp
        apptoolpageslifetime_content_groups.cpp
        apptoolpageslifetime_content_shading.cpp
        apptoolpageslifetime_content_structure.cpp
        apptoolpageslifetime_content_tag.cpp
        apptoolpageslifetime_content_accessibility.cpp
        apptoolpageslifetime_content_performance.cpp
        apptoolpageslifetime_pagenumbers.cpp
        apptoolpageslifetime_ocr.cpp
        # Joint stage O5 + O6 + O8: the scenarios of the two new tools (the packages of the stage edit these two files)
        apptoolpageslifetime_ocrbatch.cpp
        apptoolpageslifetime_preparescans.cpp
        apptoolpageslifetime_prepareviews.cpp
        apptoolpageslifetime_scan.cpp
        apptoolpageslifetime_shortcuts.cpp
    )
    target_link_libraries(UnitTestsAppToolPagesLifetime PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolPagesLifetime REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolPagesLifetime PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolPagesLifetime "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolPagesLifetime")
    set_tests_properties(UnitTestsAppToolPagesLifetime PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    # Check 9 of the lifetime victims (lifetimevictimcheck.h), as UnitTestsAppSettingsLifetime
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        target_link_libraries(UnitTestsAppToolPagesLifetime PRIVATE Qt6::CorePrivate)
    endif()

    # The own tab of a tool (step 2 of phase 2, package B1): the tab, its host, the layout,
    # the close questions, the result of a new document, Blank without the dialog, MCP
    add_executable(UnitTestsAppToolOwnTab
        tst_apptoolowntabtest.cpp
    )
    target_link_libraries(UnitTestsAppToolOwnTab PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolOwnTab REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolOwnTab PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolOwnTab "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolOwnTab")
    set_tests_properties(UnitTestsAppToolOwnTab PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The menus of the tabs of the main window, the list of the open tabs, the close of more tabs by one
    # question, Reopen Closed Tab
    add_executable(UnitTestsAppTabs
        tst_apptabstest.cpp
    )
    target_link_libraries(UnitTestsAppTabs PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppTabs REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppTabs PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppTabs "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppTabs")
    set_tests_properties(UnitTestsAppTabs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The inputs of a tool with more inputs (step 2 of phase 2, package B2): the input list,
    # its loader, the password dialog, the previews of the inputs, the chooser Multiple
    add_executable(UnitTestsAppToolInputs
        tst_apptoolinputstest.cpp
    )
    target_link_libraries(UnitTestsAppToolInputs PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolInputs REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolInputs PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolInputs "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolInputs")
    set_tests_properties(UnitTestsAppToolInputs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The owner password, when an action needs a permission (step 2 of phase 2, package O):
    # the shared check of the permissions, the unlock for the session, the routed actions, MCP
    add_executable(UnitTestsAppOwnerPassword
        tst_appownerpasswordtest.cpp
    )
    target_link_libraries(UnitTestsAppOwnerPassword PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::PrintSupport Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppOwnerPassword REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppOwnerPassword PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppOwnerPassword "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppOwnerPassword")
    set_tests_properties(UnitTestsAppOwnerPassword PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The GUI of Blank PDF (step 2 of phase 2, package D): the frames, the limits of the fields,
    # the replacement of the own tab by the new document, MCP
    add_executable(UnitTestsAppToolBlank
        tst_apptoolblanktest.cpp
    )
    target_link_libraries(UnitTestsAppToolBlank PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolBlank REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolBlank PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolBlank "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolBlank")
    set_tests_properties(UnitTestsAppToolBlank PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The GUI of Merge (step 2 of phase 2, package C): the frames, the files and the pages, the
    # plan and its Undo / Redo, the keys, the drop, the run and the partial result, MCP
    add_executable(UnitTestsAppToolMerge
        tst_apptoolmergetest.cpp
    )
    target_link_libraries(UnitTestsAppToolMerge PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolMerge REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolMerge PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolMerge "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolMerge")
    set_tests_properties(UnitTestsAppToolMerge PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The GUI of the tools of step 3a of phase 2 (Pages, plan chapter 8): package A Split and
    # Extract Pages, B Crop / Resize / Set Page Boxes, C Insert Pages and Add Image as Page,
    # D Images to PDF and Interleave Pages - each package writes its file. Step 3b (Manage Pages,
    # plan 8): package M3 the GUI, M4 the assembly files and the recent assemblies
    foreach(PDF4QT_PAGES_TEST AppToolSplit AppToolPageGeometry AppToolInsert AppToolImages AppToolManage AppAssembly AppToolPageNumbers)
        string(TOLOWER ${PDF4QT_PAGES_TEST} PDF4QT_PAGES_TEST_FILE)
        add_executable(UnitTests${PDF4QT_PAGES_TEST}
            tst_${PDF4QT_PAGES_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_PAGES_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_PAGES_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_PAGES_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_PAGES_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_PAGES_TEST}")
        set_tests_properties(UnitTests${PDF4QT_PAGES_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # The application side of a tool of the first batch (plan, chapter 8): the waves and the
    # parallel parts of package 2 add only their file tst_apptool<part>test.cpp, a target
    # comes with the next configuration
    foreach(PDF4QT_TOOL_TEST Compress Pages Protect Structure ExtractText)
        string(TOLOWER ${PDF4QT_TOOL_TEST} PDF4QT_TOOL_TEST_FILE)
        if(EXISTS "${CMAKE_CURRENT_SOURCE_DIR}/tst_apptool${PDF4QT_TOOL_TEST_FILE}test.cpp")
            add_executable(UnitTestsAppTool${PDF4QT_TOOL_TEST}
                tst_apptool${PDF4QT_TOOL_TEST_FILE}test.cpp
            )
            target_link_libraries(UnitTestsAppTool${PDF4QT_TOOL_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
            pdf4qt_target_precompile_headers(UnitTestsAppTool${PDF4QT_TOOL_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
            set_target_properties(UnitTestsAppTool${PDF4QT_TOOL_TEST} PROPERTIES
                WIN32_EXECUTABLE OFF
                MACOSX_BUNDLE OFF
                QT_EXCLUDE_FROM_TRANSLATION ON
                RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
            )
            add_test(UnitTestsAppTool${PDF4QT_TOOL_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppTool${PDF4QT_TOOL_TEST}")
            set_tests_properties(UnitTestsAppTool${PDF4QT_TOOL_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
        endif()
    endforeach()
endif()


# The MCP server (step 7). UnitTestsMcp: Pdf4QtLibMcp alone (QCoreApplication,
# the fake host, the scripted client of both eras - wave 0 and package A; the
# client is the object library UnitTestsMcpTestClient at the top of the file).
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsMcp
        tst_mcptest.cpp
        fakemcphost.h
    )
    target_link_libraries(UnitTestsMcp PRIVATE UnitTestsMcpTestClient Pdf4QtLibMcp Pdf4QtLibCore Qt6::Core Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsMcp REUSE_FROM UnitTestsMcpTestClient)
    set_target_properties(UnitTestsMcp PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsMcp "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsMcp")
endif()

# The MCP server in the application (step 7): wave 0 and package B in
# UnitTestsAppMcp, package C in UnitTestsAppMcpEdit, package E in UnitTestsAppAi,
# package D in UnitTestsAppMcpContent, all with the fixture appmcpfixture (the
# fixture of the document tab with the controller, the host and the client);
# UnitTestsAppXfa: the paged XFA forms of step 8 (document tab and MCP)
# Edit Content, stage E6, one program and one source per package: P61b the tool edit.content through the bridge and
# the confirmation of its changes (UnitTestsAppMcpEditCatalog: tst_appmcpeditcatalogtest.cpp; with the fixtures of
# the tools - it opens the tool in the tab), P61c the documentation of the assistant checked against the behavior
# (UnitTestsAppMcpEditDocs: tst_appmcpeditdocstest.cpp); Add Page Numbers, P83: the action page-numbers and its
# section of edit.md (UnitTestsAppMcpEditPageNumbers: tst_appmcpeditpagenumberstest.cpp); Recognize Text, stage O7,
# package MCP: the action ocr of the tool convert (UnitTestsAppMcpConvertOcr: tst_appmcpconvertocrtest.cpp)
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    foreach(PDF4QT_MCP_TEST
            AppMcp
            AppMcpEdit
            AppAi
            AppMcpContent
            AppMcpLifetime
            AppXfa
            AppMcpEditCatalog
            AppMcpEditDocs
            AppMcpEditPageNumbers
            AppMcpConvertOcr)
        string(TOLOWER "${PDF4QT_MCP_TEST}" PDF4QT_MCP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_MCP_TEST}
            tst_${PDF4QT_MCP_TEST_FILE}test.cpp
            testdocumenttool.h
        )
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_MCP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        target_link_libraries(UnitTests${PDF4QT_MCP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        set_target_properties(UnitTests${PDF4QT_MCP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_MCP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_MCP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_MCP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()
    # The print of a paged XFA form (the printers of the test)
    target_link_libraries(UnitTestsAppXfa PRIVATE Qt6::PrintSupport)
    # The tool Edit Content open in the tab of the document of a request (stage E6, P61b)
    target_link_libraries(UnitTestsAppMcpEditCatalog PRIVATE UnitTestsAppToolsFixture UnitTestsAppToolShellFixture)
    # Check 9 of the lifetime victims (lifetimevictimcheck.h), as UnitTestsAppSettingsLifetime
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        target_link_libraries(UnitTestsAppMcpLifetime PRIVATE Qt6::CorePrivate)
    endif()

    # The MCP actions of the tools of step 3a of phase 2 over HTTP (plan 7, 8): each package
    # registers its cases in its own file appmcppages_<package>.cpp
    add_executable(UnitTestsAppMcpPages
        tst_appmcppagestest.cpp
        appmcppages.h
        appmcppages_split.cpp
        appmcppages_geometry.cpp
        appmcppages_insert.cpp
        appmcppages_images.cpp
        appmcppages_manage.cpp
    )
    pdf4qt_target_precompile_headers(UnitTestsAppMcpPages REUSE_FROM UnitTestsAppDocumentFixture)
    target_link_libraries(UnitTestsAppMcpPages PRIVATE UnitTestsAppDocumentFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    set_target_properties(UnitTestsAppMcpPages PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppMcpPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppMcpPages")
    set_tests_properties(UnitTestsAppMcpPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Generic lifetime test of the pages (step 9): every route of the route table opened,
# closed and deleted in every order and from every signal. It tracks the living
# objects by the hooks of QtCore (private headers), so it is built only when they
# are installed.
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    find_package(Qt6 QUIET COMPONENTS CorePrivate)
    if(TARGET Qt6::CorePrivate)
        add_executable(UnitTestsAppPagesLifetime
            tst_apppageslifetimetest.cpp
        )
        pdf4qt_target_precompile_headers(UnitTestsAppPagesLifetime REUSE_FROM UnitTestsAppDocumentFixture)
        target_link_libraries(UnitTestsAppPagesLifetime PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test Qt6::CorePrivate)
        set_target_properties(UnitTestsAppPagesLifetime PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTestsAppPagesLifetime "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppPagesLifetime")
        set_tests_properties(UnitTestsAppPagesLifetime PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    else()
        message(STATUS "UnitTestsAppPagesLifetime is not built: the private headers of QtCore (Qt6::CorePrivate) are not installed")
    endif()
endif()

# Several real instances of the new application on one data folder (step 9): the
# test starts itself as full application instances (child mode --multi-child -
# the instance guard, the context and the window of main.cpp) and the executable
# PDF4QT, drives them by a local socket and reads what the user would see
if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    add_executable(UnitTestsAppMultiInstance
        tst_appmultiinstancetest.cpp
    )
    pdf4qt_target_precompile_headers(UnitTestsAppMultiInstance REUSE_FROM UnitTestsAppDocumentFixture)
    target_link_libraries(UnitTestsAppMultiInstance PRIVATE UnitTestsAppDocumentFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    add_dependencies(UnitTestsAppMultiInstance Pdf4QtApp)
    set_target_properties(UnitTestsAppMultiInstance PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppMultiInstance "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppMultiInstance")
    set_tests_properties(UnitTestsAppMultiInstance PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# The core of the tools of phase 2 (Pdf4QtLibCore, step 6 package D): the extended
# data of the catalog, the suggestions of the next tools, the tool interface, its
# parameters, results and registry
add_executable(UnitTestsDocumentTool
    tst_documenttooltest.cpp
    testdocumenttool.h
)
target_link_libraries(UnitTestsDocumentTool PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentTool REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentTool PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentTool "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentTool")
set_tests_properties(UnitTestsDocumentTool PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The core of the tools of step 3a of phase 2 (Pages, plan chapter 8): package A the splitter
# and Split / Extract Pages, B the page geometry, C the insertion, D the image layout, Images to
# PDF and Interleave Pages - each package writes its file. Step 3b (Manage Pages, plan 8): package
# M1 the assembly and its tool, M2 the arrangement of a document
foreach(PDF4QT_PAGES_TEST DocumentSplitter DocumentToolSplit DocumentPageGeometry DocumentToolInsert DocumentToolImages
                          DocumentAssembly DocumentToolManage DocumentMergerArrange)
    string(TOLOWER ${PDF4QT_PAGES_TEST} PDF4QT_PAGES_TEST_FILE)
    add_executable(UnitTests${PDF4QT_PAGES_TEST}
        tst_${PDF4QT_PAGES_TEST_FILE}test.cpp
    )
    target_link_libraries(UnitTests${PDF4QT_PAGES_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_PAGES_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_PAGES_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_PAGES_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_PAGES_TEST}")
    set_tests_properties(UnitTests${PDF4QT_PAGES_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()
# The command PdfTool separate runs the splitter of Split (Q16, B36-B38)
if(TARGET PdfTool)
    target_compile_definitions(UnitTestsDocumentToolSplit PRIVATE PDF4QT_TEST_PDFTOOL="$<TARGET_FILE:PdfTool>")
    add_dependencies(UnitTestsDocumentToolSplit PdfTool)
endif()

# The tool Compress of Pdf4QtLibCore and the streaming and cancellation of the
# optimizers below it (phase 2, first batch, wave A)
add_executable(UnitTestsDocumentToolCompress
    tst_documenttoolcompresstest.cpp
)
target_link_libraries(UnitTestsDocumentToolCompress PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolCompress REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentToolCompress PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolCompress "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolCompress")
set_tests_properties(UnitTestsDocumentToolCompress PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Every tool of the core over the real PDF files of a folder, which is not in the repository.
# A plain ctest run skips it at once: the run is asked for by PDF4QT_TOOL_CORPUS_DIRECTORY=<folder>
# or PDF4QT_TOOL_CORPUS_RUN=1 (the default folder below) and is split per row by the runners.
add_executable(UnitTestsDocumentToolCorpus
    tst_documenttoolcorpustest.cpp
)
target_link_libraries(UnitTestsDocumentToolCorpus PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolCorpus REUSE_FROM UnitTestsPchCore)
target_compile_definitions(UnitTestsDocumentToolCorpus PRIVATE PDF4QT_TOOL_CORPUS_DIRECTORY="${CMAKE_SOURCE_DIR}/testpdf")
set_target_properties(UnitTestsDocumentToolCorpus PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolCorpus "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolCorpus")
set_tests_properties(UnitTestsDocumentToolCorpus PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tool of package 2 of phase 2, first batch (a stub until the package)
add_executable(UnitTestsDocumentToolPages
    tst_documenttoolpagestest.cpp
)
target_link_libraries(UnitTestsDocumentToolPages PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolPages REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentToolPages PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolPages")
set_tests_properties(UnitTestsDocumentToolPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The core of Merge and Blank PDF (PDFDocumentMerger, PDFImagePageFactory), step 2 of phase 2
add_executable(UnitTestsDocumentMerger
    tst_documentmergertest.cpp
    mergetestpdf.h
)
target_link_libraries(UnitTestsDocumentMerger PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentMerger REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentMerger PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentMerger "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentMerger")
set_tests_properties(UnitTestsDocumentMerger PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tools Merge and Blank PDF of the core (parameters, plan, validation, results)
add_executable(UnitTestsDocumentToolMerge
    tst_documenttoolmergetest.cpp
    mergetestpdf.h
)
target_link_libraries(UnitTestsDocumentToolMerge PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolMerge REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentToolMerge PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolMerge "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolMerge")
set_tests_properties(UnitTestsDocumentToolMerge PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
# The command PdfTool unite runs the merger of the tool (Q12, B15)
if(TARGET PdfTool)
    target_compile_definitions(UnitTestsDocumentToolMerge PRIVATE PDF4QT_TEST_PDFTOOL="$<TARGET_FILE:PdfTool>")
    add_dependencies(UnitTestsDocumentToolMerge PdfTool)
endif()

# The tool of package 2 of phase 2, first batch (a stub until the package)
add_executable(UnitTestsDocumentToolProtect
    tst_documenttoolprotecttest.cpp
)
target_link_libraries(UnitTestsDocumentToolProtect PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolProtect REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentToolProtect PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolProtect "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolProtect")
set_tests_properties(UnitTestsDocumentToolProtect PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tool of package 2 of phase 2, first batch (a stub until the package)
add_executable(UnitTestsDocumentToolStructure
    tst_documenttoolstructuretest.cpp
)
target_link_libraries(UnitTestsDocumentToolStructure PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentToolStructure REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentToolStructure PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolStructure "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolStructure")
set_tests_properties(UnitTestsDocumentToolStructure PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The walks over the object graph (PDFObjectWalk) of the tools of phase 2 and of the core
add_executable(UnitTestsObjectWalk
    tst_objectwalktest.cpp
)
target_link_libraries(UnitTestsObjectWalk PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsObjectWalk REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsObjectWalk PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsObjectWalk "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsObjectWalk")
set_tests_properties(UnitTestsObjectWalk PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# The tool of package 2 of phase 2, first batch (a stub until the package)
add_executable(UnitTestsDocumentToolExtractText
    tst_documenttoolextracttexttest.cpp
)
target_link_libraries(UnitTestsDocumentToolExtractText PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
target_compile_definitions(UnitTestsDocumentToolExtractText PRIVATE PDF4QT_TEST_FONT_DIRECTORY="${CMAKE_SOURCE_DIR}/Pdf4QtLibFluent/resources/fonts")
pdf4qt_target_precompile_headers(UnitTestsDocumentToolExtractText REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsDocumentToolExtractText PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentToolExtractText "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentToolExtractText")
set_tests_properties(UnitTestsDocumentToolExtractText PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Properties of the annotations read and written by PDFAnnotationPropertyEditor
# (Pdf4QtLibCore, step 4 package B)
add_executable(UnitTestsAnnotationProperties
    tst_annotationpropertiestest.cpp
)
target_link_libraries(UnitTestsAnnotationProperties PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsAnnotationProperties REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsAnnotationProperties PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsAnnotationProperties "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAnnotationProperties")
set_tests_properties(UnitTestsAnnotationProperties PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Text index of a whole document and the search in it, page labels (Pdf4QtLibCore, step 3)
add_executable(UnitTestsDocumentTextIndex
    tst_documenttextindextest.cpp
)
target_link_libraries(UnitTestsDocumentTextIndex PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsDocumentTextIndex REUSE_FROM UnitTestsPchCore)
target_compile_definitions(UnitTestsDocumentTextIndex PRIVATE PDF4QT_TEST_FONT_DIRECTORY="${CMAKE_SOURCE_DIR}/Pdf4QtLibFluent/resources/fonts")
set_target_properties(UnitTestsDocumentTextIndex PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsDocumentTextIndex "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsDocumentTextIndex")
set_tests_properties(UnitTestsDocumentTextIndex PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Step 4 of phase 2 (plan 8, R4-21), the core: the skeleton the rasterizer pool (R4-16) and the
# list of the images (R4-3); package P1 Optimize Images with Grayscale and the exports, P3 the tool
# Black & White (its creator stays in UnitTestsBitonalDocument), P4 the text stream and Audio Book
foreach(PDF4QT_STEP4_CORE_TEST RasterizerPool DocumentImageList DocumentToolOptimizeImages DocumentToolExport DocumentToolBitonal DocumentTextFlow DocumentToolAudioBook)
    string(TOLOWER "${PDF4QT_STEP4_CORE_TEST}" PDF4QT_STEP4_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_STEP4_CORE_TEST}
        tst_${PDF4QT_STEP4_CORE_TEST_FILE}test.cpp
    )
    target_link_libraries(UnitTests${PDF4QT_STEP4_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP4_CORE_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_STEP4_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_STEP4_CORE_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP4_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_STEP4_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Step 5 of phase 2 (plan 9 with R5-13), the core: package P1a the security handlers with the shared
# cryptographic helpers (skeleton) and the strength of a password, P1b the tools of the encryption
foreach(PDF4QT_STEP5_CORE_TEST SecurityHandler PasswordStrength DocumentToolEncryption)
    string(TOLOWER "${PDF4QT_STEP5_CORE_TEST}" PDF4QT_STEP5_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_STEP5_CORE_TEST}
        tst_${PDF4QT_STEP5_CORE_TEST_FILE}test.cpp
    )
    target_link_libraries(UnitTests${PDF4QT_STEP5_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP5_CORE_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_STEP5_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_STEP5_CORE_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP5_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_STEP5_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# P1a: the algorithms of ISO 32000-2 7.6 written in the test over the ciphers of OpenSSL, the PKCS#12
# of the test made at run time (OpenSSL adds no definition, the precompiled header stays reused)
target_link_libraries(UnitTestsSecurityHandler PRIVATE OpenSSL::Crypto)

# Step 6 of phase 2 (plan 9 with R6-23), the core: package P1a the verification of signatures, P2 the
# tools of the signatures and the drawing, P3 the redaction of the pages and its tool (UnitTestsSignatureBuilder
# of P2 exists already)
foreach(PDF4QT_STEP6_CORE_TEST SignatureVerification DocumentToolSignature DocumentToolSignByHand Redact DocumentToolRedact)
    string(TOLOWER "${PDF4QT_STEP6_CORE_TEST}" PDF4QT_STEP6_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_STEP6_CORE_TEST}
        tst_${PDF4QT_STEP6_CORE_TEST_FILE}test.cpp
    )
    target_link_libraries(UnitTests${PDF4QT_STEP6_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP6_CORE_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_STEP6_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_STEP6_CORE_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP6_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_STEP6_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# P1a: the signatures of the test are made by CMS of OpenSSL at run time (no definition, the precompiled
# header stays reused)
target_link_libraries(UnitTestsSignatureVerification PRIVATE OpenSSL::Crypto)

# P1b: the client of the timestamp authority against a local test authority (TS_RESP_CTX of OpenSSL, a
# QTcpServer on the loopback; never the internet). Network: no donor of a precompiled header (as
# UnitTestsTimestamp)
add_executable(UnitTestsTimestampClient tst_timestampclienttest.cpp)
target_link_libraries(UnitTestsTimestampClient PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Network Qt6::Test OpenSSL::Crypto)
set_target_properties(UnitTestsTimestampClient PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsTimestampClient "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsTimestampClient")
set_tests_properties(UnitTestsTimestampClient PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

# Step 7a + 7b of phase 2 (plan 8, 9.2 with R7-17), the core: the skeleton the writer of the exports
# (TableWriter), package P1a statistics and inspector, P1b the report, P3a ink coverage and output preview,
# P3b soft proof; the color spaces and the PDF of the report (owner 2026-12-24)
foreach(PDF4QT_STEP7_CORE_TEST TableWriter TablePdfWriter ObjectStatistics ObjectInspector DocumentReport DocumentColorSpaces InkCoverage OutputPreview SoftProof)
    string(TOLOWER "${PDF4QT_STEP7_CORE_TEST}" PDF4QT_STEP7_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_STEP7_CORE_TEST}
        tst_${PDF4QT_STEP7_CORE_TEST_FILE}test.cpp
    )
    target_link_libraries(UnitTests${PDF4QT_STEP7_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP7_CORE_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_STEP7_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_STEP7_CORE_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP7_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_STEP7_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# Step 7c of phase 2 (plan 8, 9.2), the core: package P5 the comparison (Diff: PDFDiff, the report, the tool
# Compare; Measure is the existing UnitTestsMeasure of P7, R7-20), the skeleton the search of the installed ICC
# profiles of Linux and macOS (ColorProfiles, owner 18. 11.)
foreach(PDF4QT_STEP7C_CORE_TEST Diff ColorProfiles)
    string(TOLOWER "${PDF4QT_STEP7C_CORE_TEST}" PDF4QT_STEP7C_CORE_TEST_FILE)
    add_executable(UnitTests${PDF4QT_STEP7C_CORE_TEST}
        tst_${PDF4QT_STEP7C_CORE_TEST_FILE}test.cpp
    )
    target_link_libraries(UnitTests${PDF4QT_STEP7C_CORE_TEST} PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP7C_CORE_TEST} REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTests${PDF4QT_STEP7C_CORE_TEST} PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTests${PDF4QT_STEP7C_CORE_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP7C_CORE_TEST}")
    set_tests_properties(UnitTests${PDF4QT_STEP7C_CORE_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endforeach()

# P5: PdfTool diff runs the tool Compare of the core
if(TARGET PdfTool)
    target_compile_definitions(UnitTestsDiff PRIVATE PDF4QT_TEST_PDFTOOL="$<TARGET_FILE:PdfTool>")
    add_dependencies(UnitTestsDiff PdfTool)
endif()

# P1b: the commands PdfTool info*, xml run the core of Document Report (R7-5, B164, B176, B178, B180, B189)
if(TARGET PdfTool)
    target_compile_definitions(UnitTestsDocumentReport PRIVATE PDF4QT_TEST_PDFTOOL="$<TARGET_FILE:PdfTool>")
    add_dependencies(UnitTestsDocumentReport PdfTool)
endif()

# P3a: the commands PdfTool ink-coverage and info-inks run the core of Ink Coverage (B163, B179, B197)
if(TARGET PdfTool)
    target_compile_definitions(UnitTestsInkCoverage PRIVATE PDF4QT_TEST_PDFTOOL="$<TARGET_FILE:PdfTool>")
    add_dependencies(UnitTestsInkCoverage PdfTool)
endif()

# Fix wave of step 7: PdfTool statistics runs the core of Document Statistics ("Repaired when opened", plan 4.2)
if(TARGET PdfTool)
    target_compile_definitions(UnitTestsObjectStatistics PRIVATE PDF4QT_TEST_PDFTOOL="$<TARGET_FILE:PdfTool>")
    add_dependencies(UnitTestsObjectStatistics PdfTool)
endif()

# P4: the text of the test documents is drawn by the bundled Inter font (the offscreen platform has none)
foreach(PDF4QT_STEP4_FONT_TEST DocumentTextFlow DocumentToolAudioBook TablePdfWriter)
    target_compile_definitions(UnitTests${PDF4QT_STEP4_FONT_TEST} PRIVATE PDF4QT_TEST_FONT_DIRECTORY="${CMAKE_SOURCE_DIR}/Pdf4QtLibFluent/resources/fonts")
endforeach()

# The coder of the scanned pages (package S1), the core library alone
add_executable(UnitTestsScannedPages
    tst_scannedpagestest.cpp
)
target_link_libraries(UnitTestsScannedPages PRIVATE Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
pdf4qt_target_precompile_headers(UnitTestsScannedPages REUSE_FROM UnitTestsPchCore)
set_target_properties(UnitTestsScannedPages PROPERTIES
    WIN32_EXECUTABLE OFF
    MACOSX_BUNDLE OFF
    QT_EXCLUDE_FROM_TRANSLATION ON
    RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
)
add_test(UnitTestsScannedPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsScannedPages")
set_tests_properties(UnitTestsScannedPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

if(NOT PDF4QT_BUILD_ONLY_CORE_LIBRARY)
    # Step 4 of phase 2, package P4: the speech synthesis of Pdf4QtSpeech (the engine mock of Qt)
    add_executable(UnitTestsSpeech
        tst_speechtest.cpp
    )
    target_link_libraries(UnitTestsSpeech PRIVATE Pdf4QtSpeech Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsSpeech REUSE_FROM UnitTestsPchCore)
    set_target_properties(UnitTestsSpeech PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsSpeech "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSpeech")
    set_tests_properties(UnitTestsSpeech PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Scan to PDF: the service of the scanners with the fake scanner and the core
    # tool; the fake scanner is compiled into both (a test of the application has it from UnitTestsAppDocumentFixture)
    foreach(PDF4QT_SCAN_TEST Scanner DocumentToolScan)
        string(TOLOWER "${PDF4QT_SCAN_TEST}" PDF4QT_SCAN_TEST_FILE)
        add_executable(UnitTests${PDF4QT_SCAN_TEST}
            tst_${PDF4QT_SCAN_TEST_FILE}test.cpp
            testscannerbackend.cpp
            testscannerbackend.h
        )
        target_link_libraries(UnitTests${PDF4QT_SCAN_TEST} PRIVATE Pdf4QtScanner Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_SCAN_TEST} REUSE_FROM UnitTestsPchCore)
        set_target_properties(UnitTests${PDF4QT_SCAN_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_SCAN_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_SCAN_TEST}")
        set_tests_properties(UnitTests${PDF4QT_SCAN_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # The scanners of Linux over a library made in the test (package S3); only its header is needed. The rows of the
    # virtual device run with PDF4QT_TEST_SANE_LIBRARY_DIR (tst_sanescannertest.cpp).
    if(PDF4QT_SCANNER_BACKEND STREQUAL "SANE")
        add_executable(UnitTestsSaneScanner
            tst_sanescannertest.cpp
        )
        target_include_directories(UnitTestsSaneScanner PRIVATE ${SANE_INCLUDE_DIR})
        target_link_libraries(UnitTestsSaneScanner PRIVATE Pdf4QtScanner Pdf4QtLibCore Qt6::Core Qt6::Gui Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTestsSaneScanner REUSE_FROM UnitTestsPchCore)
        set_target_properties(UnitTestsSaneScanner PROPERTIES
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTestsSaneScanner "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsSaneScanner")
        set_tests_properties(UnitTestsSaneScanner PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()

    # The scanners of Windows (package S2) over fake COM objects; no scanner is asked
    if(PDF4QT_SCANNER_BACKEND STREQUAL "WIA")
        add_executable(UnitTestsWiaScanner
            tst_wiascannertest.cpp
        )
        target_link_libraries(UnitTestsWiaScanner PRIVATE Pdf4QtScanner Pdf4QtLibCore wiaguid ole32 oleaut32 Qt6::Core Qt6::Gui Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTestsWiaScanner REUSE_FROM UnitTestsPchCore)
        set_target_properties(UnitTestsWiaScanner PROPERTIES
            WIN32_EXECUTABLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTestsWiaScanner "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsWiaScanner")
        set_tests_properties(UnitTestsWiaScanner PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endif()

    # The page of Scan to PDF (UnitTestsAppToolScan: tst_apptoolscantest.cpp, one file per package)
    add_executable(UnitTestsAppToolScan
        tst_apptoolscantest.cpp
    )
    target_link_libraries(UnitTestsAppToolScan PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolScan REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolScan PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolScan "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolScan")
    set_tests_properties(UnitTestsAppToolScan PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The toolbar, the right panel, the texts, Save as PDF... and the result of Scan to PDF (package S6)
    add_executable(UnitTestsAppToolScanPanel
        tst_apptoolscanpaneltest.cpp
    )
    target_link_libraries(UnitTestsAppToolScanPanel PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolScanPanel REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolScanPanel PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolScanPanel "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolScanPanel")
    set_tests_properties(UnitTestsAppToolScanPanel PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Every way out of Scan to PDF with scanned pages: the close, the quit, the end of the session of the system
    add_executable(UnitTestsAppToolScanLeave
        tst_apptoolscanleavetest.cpp
    )
    target_link_libraries(UnitTestsAppToolScanLeave PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolScanLeave REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolScanLeave PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolScanLeave "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolScanLeave")
    set_tests_properties(UnitTestsAppToolScanLeave PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The unsaved work of the tools of pages while they run (the close, another route, the quit, the end of the session)
    add_executable(UnitTestsAppToolUnsavedWorkPages
        tst_apptoolunsavedworkpagestest.cpp
    )
    target_link_libraries(UnitTestsAppToolUnsavedWorkPages PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolUnsavedWorkPages REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolUnsavedWorkPages PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolUnsavedWorkPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolUnsavedWorkPages")
    set_tests_properties(UnitTestsAppToolUnsavedWorkPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Leaving a tool with unsaved work while it runs: Edit Content, Recognize Text
    add_executable(UnitTestsAppToolUnsavedWork
        tst_apptoolunsavedworktest.cpp
        testunsavedwork.h
    )
    target_link_libraries(UnitTestsAppToolUnsavedWork PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolUnsavedWork REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolUnsavedWork PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolUnsavedWork "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolUnsavedWork")
    set_tests_properties(UnitTestsAppToolUnsavedWork PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The help page and What's New of Scan to PDF against the program
    add_executable(UnitTestsAppToolScanHelp
        tst_apptoolscanhelptest.cpp
    )
    target_compile_definitions(UnitTestsAppToolScanHelp PRIVATE PDF4QT_SOURCE_DIRECTORY="${CMAKE_SOURCE_DIR}")
    target_link_libraries(UnitTestsAppToolScanHelp PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolScanHelp REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolScanHelp PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolScanHelp "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolScanHelp")
    set_tests_properties(UnitTestsAppToolScanHelp PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The list of the scanned pages and the commands over them (package S4)
    add_executable(UnitTestsAppToolScanPages
        tst_apptoolscanpagestest.cpp
    )
    target_link_libraries(UnitTestsAppToolScanPages PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolScanPages REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolScanPages PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolScanPages "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolScanPages")
    set_tests_properties(UnitTestsAppToolScanPages PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # The canvas of Scan to PDF: its states, the page, the preview with the frame of the area (package S5)
    add_executable(UnitTestsAppToolScanCanvas
        tst_apptoolscancanvastest.cpp
    )
    target_link_libraries(UnitTestsAppToolScanCanvas PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppToolScanCanvas REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppToolScanCanvas PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppToolScanCanvas "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppToolScanCanvas")
    set_tests_properties(UnitTestsAppToolScanCanvas PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Step 4 of phase 2 (plan 8, R4-21), the application: the GUI of package P1 (PDF to Images and the
    # written files of the result dialog), P2 (Optimize Images, Grayscale, Extract Images), P3 (Black &
    # White), P4 (Audio Book); the MCP actions of the integration (optimize, convert)
    foreach(PDF4QT_STEP4_APP_TEST AppToolExport AppToolOptimizeImages AppToolBitonal AppToolAudioBook AppMcpOptimize AppMcpConvert)
        string(TOLOWER "${PDF4QT_STEP4_APP_TEST}" PDF4QT_STEP4_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_STEP4_APP_TEST}
            tst_${PDF4QT_STEP4_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_STEP4_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP4_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_STEP4_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_STEP4_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP4_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_STEP4_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Step 5 of phase 2 (plan 9 with R5-13), the application: the GUI of the encryption (P2, the second
    # source of P3), the dialogs of the certificates (P3), the MCP actions protect.* (P4)
    add_executable(UnitTestsAppToolEncryption
        tst_apptoolencryptiontest.cpp
        tst_apptoolencryptiontest_certificate.cpp
        apptoolencryption.h
    )
    add_executable(UnitTestsAppCertificateDialogs
        tst_appcertificatedialogstest.cpp
    )
    add_executable(UnitTestsAppMcpProtect
        tst_appmcpprotecttest.cpp
        appmcpstep5.h
        appmcpstep6.h
    )
    foreach(PDF4QT_STEP5_APP_TEST AppToolEncryption AppCertificateDialogs AppMcpProtect)
        target_link_libraries(UnitTests${PDF4QT_STEP5_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP5_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_STEP5_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_STEP5_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP5_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_STEP5_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Step 6 of phase 2 (plan 9 with R6-23, R6-27), the application: the GUI of the signatures (P4), of
    # the redaction and of Manage Certificates (P5); the precompiled header of the root fixture
    foreach(PDF4QT_STEP6_APP_TEST AppToolSignature AppToolSignByHand AppToolRedact AppToolCertificates)
        string(TOLOWER "${PDF4QT_STEP6_APP_TEST}" PDF4QT_STEP6_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_STEP6_APP_TEST}
            tst_${PDF4QT_STEP6_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_STEP6_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP6_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_STEP6_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_STEP6_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP6_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_STEP6_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # The rules of the usages are checked on real X.509 certificates made by OpenSSL at run time
    # (signingUsageRules; no definition, the precompiled header stays reused); Sign with Certificate runs
    # against a local timestamp authority made by TS_RESP_CTX of OpenSSL (never the internet)
    target_link_libraries(UnitTestsAppToolCertificates PRIVATE OpenSSL::Crypto)
    target_link_libraries(UnitTestsAppToolSignature PRIVATE OpenSSL::Crypto)

    # Step 7a + 7b of phase 2 (plan 8, 9.2 with R7-17), the application: the skeleton the shared parts of the
    # analysis tools (AppToolAnalysis: the kept result and its stale state, the export, the formatter), the GUI
    # of package P2 (Statistics, Object Inspector, Report) and of package P4 (Ink Coverage, Output Preview, Soft
    # Proofing), the MCP actions of review (AppMcpReview, the MCP package); the precompiled header of the root fixture
    foreach(PDF4QT_STEP7_APP_TEST AppToolAnalysis AppToolStatistics AppToolObjectInspector AppToolReport AppToolInkCoverage AppToolOutputPreview AppToolSoftProof AppMcpReview)
        string(TOLOWER "${PDF4QT_STEP7_APP_TEST}" PDF4QT_STEP7_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_STEP7_APP_TEST}
            tst_${PDF4QT_STEP7_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_STEP7_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP7_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_STEP7_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_STEP7_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP7_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_STEP7_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # Soft Proofing checks the printing without the proof of the tab (printers of the test write PDF files)
    target_link_libraries(UnitTestsAppToolSoftProof PRIVATE Qt6::PrintSupport)

    # Step 7c of phase 2 (plan 8, 9.2), the application: the GUI of package P6 (Compare in its own tab; the overlay
    # and the views in UnitTestsDiffOverlay below), the GUI of package P7 (Measure) and the scales of Measure
    # (MeasureScaleRepository: the migration 4 of the skeleton, the repository of P7); the precompiled header of
    # the root fixture; AppToolLeave: leaving a tool with the unsaved work of the user and the use of an interactive
    # tool (owner 2026-11-20)
    set(PDF4QT_STEP7C_APP_TESTS AppToolCompare AppToolMeasure MeasureScaleRepository AppToolLeave)
    if(PDF4QT_DIFF_OVERLAY_TEST)
        list(APPEND PDF4QT_STEP7C_APP_TESTS DiffOverlay)
    endif()
    foreach(PDF4QT_STEP7C_APP_TEST ${PDF4QT_STEP7C_APP_TESTS})
        string(TOLOWER "${PDF4QT_STEP7C_APP_TEST}" PDF4QT_STEP7C_APP_TEST_FILE)
        add_executable(UnitTests${PDF4QT_STEP7C_APP_TEST}
            tst_${PDF4QT_STEP7C_APP_TEST_FILE}test.cpp
        )
        target_link_libraries(UnitTests${PDF4QT_STEP7C_APP_TEST} PRIVATE UnitTestsAppDocumentFixture UnitTestsAppToolsFixture UnitTestsAppToolShellFixture UnitTestsAppToolOwnTabFixture UnitTestsAppMcpFixture UnitTestsMcpTestClient Pdf4QtLibApp Pdf4QtLibMcp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Network Qt6::Test)
        pdf4qt_target_precompile_headers(UnitTests${PDF4QT_STEP7C_APP_TEST} REUSE_FROM UnitTestsAppDocumentFixture)
        set_target_properties(UnitTests${PDF4QT_STEP7C_APP_TEST} PROPERTIES
            WIN32_EXECUTABLE OFF
            MACOSX_BUNDLE OFF
            QT_EXCLUDE_FROM_TRANSLATION ON
            RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
        )
        add_test(UnitTests${PDF4QT_STEP7C_APP_TEST} "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTests${PDF4QT_STEP7C_APP_TEST}")
        set_tests_properties(UnitTests${PDF4QT_STEP7C_APP_TEST} PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
    endforeach()

    # A0 (no nested event loop), the skeleton: the asynchronous file dialogs, the choice
    # dialog answered by a signal, the leave flow and the guard of nested event loops of the tests (appasyncdialogs
    # in the root fixture); the precompiled header of the root fixture
    add_executable(UnitTestsAppAsyncDialogs
        tst_appasyncdialogstest.cpp
    )
    target_link_libraries(UnitTestsAppAsyncDialogs PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppAsyncDialogs REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppAsyncDialogs PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppAsyncDialogs "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppAsyncDialogs")
    set_tests_properties(UnitTestsAppAsyncDialogs PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")

    # Step A (deferred deletion), the skeleton in the application: the shared tokens, the A0 helpers ended by retire
    # and the fixture's retire; the precompiled header of the root fixture
    add_executable(UnitTestsAppDeferredDeletion
        tst_appdeferreddeletiontest.cpp
    )
    target_link_libraries(UnitTestsAppDeferredDeletion PRIVATE UnitTestsAppDocumentFixture Pdf4QtLibApp Pdf4QtLibWidgets Pdf4QtLibCore Pdf4QtLibFluent Qt6::Core Qt6::Gui Qt6::Widgets Qt6::Test)
    pdf4qt_target_precompile_headers(UnitTestsAppDeferredDeletion REUSE_FROM UnitTestsAppDocumentFixture)
    set_target_properties(UnitTestsAppDeferredDeletion PROPERTIES
        WIN32_EXECUTABLE OFF
        MACOSX_BUNDLE OFF
        QT_EXCLUDE_FROM_TRANSLATION ON
        RUNTIME_OUTPUT_DIRECTORY ${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}
    )
    add_test(UnitTestsAppDeferredDeletion "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}/UnitTestsAppDeferredDeletion")
    set_tests_properties(UnitTestsAppDeferredDeletion PROPERTIES ENVIRONMENT "QT_QPA_PLATFORM=offscreen")
endif()

# Check 9 of the lifetime victims (lifetimevictimcheck.h, DeletionMode::checkRetired of UnitTestsFluentLifetime)
# recognizes the own expand animation of a QTreeView by its exact address in the private part of QtWidgets, when
# its headers are installed (else lifetimevictimcheck.h reports it, UnitTestsFluentLifetime matches it by a bound)
find_package(Qt6 QUIET COMPONENTS WidgetsPrivate)
if(TARGET Qt6::WidgetsPrivate)
    foreach(PDF4QT_LIFETIME_TEST
            UnitTestsFluentLifetime
            UnitTestsAppAnnotationLifetime
            UnitTestsAppSettingsLifetime
            UnitTestsAppToolsLifetime
            UnitTestsAppToolPagesLifetime
            UnitTestsAppMcpLifetime
            UnitTestsAppPagesLifetime)
        if(TARGET ${PDF4QT_LIFETIME_TEST})
            target_link_libraries(${PDF4QT_LIFETIME_TEST} PRIVATE Qt6::WidgetsPrivate)
        endif()
    endforeach()
endif()

# No test asks a real server (testnetworkguard.cpp): the guard is a part of every test above with the application or with
# Qt Network, so a new test cannot forget it. Only the object and the library file are added - Qt6::Network itself would
# change the definitions of a test and part it from its precompiled header (CMP0131)
add_library(UnitTestsNetworkGuard OBJECT testnetworkguard.cpp)
target_link_libraries(UnitTestsNetworkGuard PRIVATE Qt6::Core Qt6::Network)
set_target_properties(UnitTestsNetworkGuard PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF QT_EXCLUDE_FROM_TRANSLATION ON)
if(TARGET Pdf4QtScanner)
    add_library(UnitTestsScannerGuard OBJECT testscannerguard.cpp)
    target_link_libraries(UnitTestsScannerGuard PRIVATE Pdf4QtScanner Qt6::Core Qt6::Gui)
    set_target_properties(UnitTestsScannerGuard PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF QT_EXCLUDE_FROM_TRANSLATION ON)
endif()
if(TARGET Pdf4QtLibApp)
    add_library(UnitTestsLanguageGuard OBJECT testlanguageguard.cpp)
    target_link_libraries(UnitTestsLanguageGuard PRIVATE Pdf4QtLibApp Qt6::Core)
    set_target_properties(UnitTestsLanguageGuard PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF QT_EXCLUDE_FROM_TRANSLATION ON)
endif()
# The store of certificates in the memory of the process (testcertificatestore.cpp) for the tests, which inject it
add_library(UnitTestsCertificateStore OBJECT testcertificatestore.cpp testcertificatestore.h)
target_link_libraries(UnitTestsCertificateStore PRIVATE Pdf4QtLibCore Qt6::Core)
set_target_properties(UnitTestsCertificateStore PROPERTIES AUTOMOC OFF AUTOUIC OFF AUTORCC OFF QT_EXCLUDE_FROM_TRANSLATION ON)
foreach(PDF4QT_TEST_TARGET SecurityHandler DocumentToolEncryption TimestampClient AppToolEncryption AppMcpProtect AppToolSignature AppToolCertificates)
    if(TARGET UnitTests${PDF4QT_TEST_TARGET})
        target_sources(UnitTests${PDF4QT_TEST_TARGET} PRIVATE $<TARGET_OBJECTS:UnitTestsCertificateStore>)
        if(WIN32)
            target_link_libraries(UnitTests${PDF4QT_TEST_TARGET} PRIVATE crypt32)
        endif()
    endif()
endforeach()
get_property(PDF4QT_TEST_TARGETS DIRECTORY PROPERTY BUILDSYSTEM_TARGETS)
foreach(PDF4QT_TEST_TARGET IN LISTS PDF4QT_TEST_TARGETS)
    get_target_property(PDF4QT_TEST_TARGET_TYPE ${PDF4QT_TEST_TARGET} TYPE)
    if(PDF4QT_TEST_TARGET_TYPE STREQUAL "EXECUTABLE")
        get_target_property(PDF4QT_TEST_TARGET_LIBRARIES ${PDF4QT_TEST_TARGET} LINK_LIBRARIES)
        # The user interface of the application is English in every test (testlanguageguard.cpp)
        if(PDF4QT_TEST_TARGET_LIBRARIES MATCHES "Pdf4QtLibApp")
            target_sources(${PDF4QT_TEST_TARGET} PRIVATE $<TARGET_OBJECTS:UnitTestsLanguageGuard>)
        endif()
        # No test looks for a real scanner (testscannerguard.cpp): the creation of the scanners of the system ends the test
        if(PDF4QT_TEST_TARGET_LIBRARIES MATCHES "Pdf4QtLibApp|Pdf4QtScanner")
            target_sources(${PDF4QT_TEST_TARGET} PRIVATE $<TARGET_OBJECTS:UnitTestsScannerGuard>)
            target_link_libraries(${PDF4QT_TEST_TARGET} PRIVATE $<TARGET_LINKER_FILE:Pdf4QtScanner>)
        endif()
        if(PDF4QT_TEST_TARGET_LIBRARIES MATCHES "Pdf4QtLibApp|Qt6::Network")
            target_sources(${PDF4QT_TEST_TARGET} PRIVATE $<TARGET_OBJECTS:UnitTestsNetworkGuard>)
            target_link_libraries(${PDF4QT_TEST_TARGET} PRIVATE $<TARGET_LINKER_FILE:Qt6::Network>)
        endif()
    endif()
endforeach()

# A0 gate: no entry into a nested event loop in Pdf4QtLibApp / Pdf4QtLibFluent (the sources are scanned, nothing is
# built); without a Python interpreter the test is not added
find_package(Python3 COMPONENTS Interpreter QUIET)
if(Python3_Interpreter_FOUND)
    add_test(NAME NestedEventLoops COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/nested_event_loops.py" --root "${PROJECT_SOURCE_DIR}" --strict)
    # The detection itself: every form of the probe snippets (nested_event_loops_probe, never compiled) is reported
    add_test(NAME NestedEventLoopsSelfTest COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/nested_event_loops.py" --self-test)

    # Each key in a handler of a tool (Pdf4QtLibApp/sources/tools) is in the list of the dialog Keyboard shortcuts or
    # reviewed with a reason; the detection itself by the snippets tool_keys_probe (never compiled)
    add_test(NAME ToolKeys COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tool_keys.py" --root "${PROJECT_SOURCE_DIR}" --strict)
    add_test(NAME ToolKeysSelfTest COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/tool_keys.py" --self-test)

    # No window of the system or of a driver and no other program while the application scans (Pdf4QtScanner and the tool
    # Scan to PDF); the detection itself by the snippets scanner_no_dialogs_probe (never compiled)
    add_test(NAME ScannerNoDialogs COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/scanner_no_dialogs.py" --root "${PROJECT_SOURCE_DIR}" --strict)
    add_test(NAME ScannerNoDialogsSelfTest COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/scanner_no_dialogs.py" --self-test)

    # The mutation run: which results are used again, the keys; with the compiler also the mutations of a small program
    set(PDF4QT_MUTATION_RUN_TREE "")
    if(MSVC AND CMAKE_CXX_COMPILER_ID STREQUAL "MSVC")
        set(PDF4QT_MUTATION_RUN_TREE --tree "${CMAKE_BINARY_DIR}")
    endif()
    add_test(NAME MutationRunSelfTest COMMAND "${Python3_EXECUTABLE}" -I "${CMAKE_CURRENT_SOURCE_DIR}/mutation_run.py" --self-test ${PDF4QT_MUTATION_RUN_TREE})
else()
    message(STATUS "Python 3 not found: the tests NestedEventLoops, NestedEventLoopsSelfTest (nested_event_loops.py), ToolKeys, ToolKeysSelfTest (tool_keys.py), ScannerNoDialogs, ScannerNoDialogsSelfTest (scanner_no_dialogs.py) and MutationRunSelfTest (mutation_run.py) are skipped")
endif()

# Pdf4QtGraphicsKernel: its kernels and the gate of its machine code
include(graphicskernel.cmake)
