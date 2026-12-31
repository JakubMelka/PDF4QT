# Keep non-packaging builds independent of Python and the Windows deployment tools.
find_program(PDF4QT_DEPLOY_PYTHON NAMES python3 python)
if(NOT PDF4QT_DEPLOY_PYTHON)
    if(PDF4QT_INSTALL_DEPENDENCIES)
        message(FATAL_ERROR "Installing UCRT64 dependencies requires Python 3.9 or newer.")
    endif()
    message(STATUS "Install Python 3.9 or newer and configure again to enable UCRT64 deployment.")
    return()
endif()

set(_scripts "${CMAKE_CURRENT_LIST_DIR}/ucrt64")
set(_deploy "${PDF4QT_DEPLOY_PYTHON}" -B "${_scripts}/deploy.py")
set(_package "${CMAKE_BINARY_DIR}/dist")
set(_archive "${CMAKE_BINARY_DIR}/PDF4QT-${PDF4QT_VERSION}-UCRT64.zip")
set(_programs Pdf4QtApp Pdf4QtLibCore Pdf4QtLibWidgets)
if(NOT PDF4QT_READER_ONLY)
    list(APPEND _programs Pdf4QtLibFluent Pdf4QtLibApp Pdf4QtScanner)
endif()
set(_args --output "${_package}" --prefix "${PDF4QT_UCRT64_ROOT}"
          --qt-core "$<TARGET_FILE:Qt6::Core>" --qt-version "${Qt6Core_VERSION}"
          --data "${CMAKE_BINARY_DIR}/${PDF4QT_INSTALL_BIN_DIR}")
if(PDF4QT_READER_ONLY)
    list(APPEND _args --reader-only)
endif()
if(TARGET Pdf4QtLibMcp)
    list(APPEND _programs Pdf4QtLibMcp)
endif()
if(TARGET Pdf4QtSpeech)
    list(APPEND _programs Pdf4QtSpeech)
    list(APPEND _args --speech)
endif()
if(TARGET PdfTool)
    list(APPEND _programs PdfTool)
else()
    list(APPEND _args --app-only)
endif()
if(PDF4QT_ENABLE_OCR)
    list(APPEND _programs Pdf4QtOcrTesseract)
    list(APPEND _args --ocr)
endif()
foreach(_target IN LISTS _programs)
    list(APPEND _args --binary "$<TARGET_FILE:${_target}>")
endforeach()

set(_deploy_all "")
if(PDF4QT_INSTALL_DEPENDENCIES)
    set(_deploy_all ALL)
    install(DIRECTORY "${_package}/" DESTINATION "${PDF4QT_INSTALL_BIN_DIR}")
endif()

# A console probe checks the isolated Qt runtime without opening the user's documents or settings.
if(CMAKE_CROSSCOMPILING)
    list(APPEND _args --probe unused)
else()
    add_executable(Pdf4QtRuntimeCheck EXCLUDE_FROM_ALL "${_scripts}/probe.cpp")
    target_link_libraries(Pdf4QtRuntimeCheck PRIVATE Qt6::Widgets)
    if(PDF4QT_READER_ONLY)
        target_compile_definitions(Pdf4QtRuntimeCheck PRIVATE PDF4QT_READER_ONLY)
    else()
        target_link_libraries(Pdf4QtRuntimeCheck PRIVATE Qt6::Network)
    endif()
    list(APPEND _args --probe "$<TARGET_FILE:Pdf4QtRuntimeCheck>")
endif()

add_custom_target(deploy ${_deploy_all}
    COMMAND ${_deploy} deploy ${_args}
    DEPENDS ${_programs} ${PDF4QT_QM_FILES}
    VERBATIM)
if(TARGET release_translations)
    add_dependencies(deploy release_translations)
endif()
add_custom_target(verify-deploy
    COMMAND ${_deploy} verify --output "${_package}"
    VERBATIM)
add_custom_target(release-zip
    COMMAND ${_deploy} archive --output "${_package}" --archive "${_archive}"
    DEPENDS deploy
    VERBATIM)
add_custom_target(test-deploy
    COMMAND "${PDF4QT_DEPLOY_PYTHON}" -B "${_scripts}/test_deploy.py"
    VERBATIM)
