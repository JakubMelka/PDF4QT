set(PDF4QT_UCRT64_ROOT "" CACHE PATH "MSYS2 UCRT64 prefix containing the Windows libraries and headers")
list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES PDF4QT_UCRT64_ROOT)

if(CMAKE_HOST_WIN32)
    if(NOT PDF4QT_UCRT64_ROOT)
        # The UCRT64 build of CMake lives in <prefix>/bin.
        get_filename_component(_bin "${CMAKE_COMMAND}" DIRECTORY)
        get_filename_component(PDF4QT_UCRT64_ROOT "${_bin}" DIRECTORY)
    endif()
    set(CMAKE_C_COMPILER "${PDF4QT_UCRT64_ROOT}/bin/gcc.exe")
    set(CMAKE_CXX_COMPILER "${PDF4QT_UCRT64_ROOT}/bin/g++.exe")
    set(CMAKE_RC_COMPILER "${PDF4QT_UCRT64_ROOT}/bin/windres.exe")
else()
    if(NOT IS_DIRECTORY "${PDF4QT_UCRT64_ROOT}")
        message(FATAL_ERROR "Set PDF4QT_UCRT64_ROOT to the extracted MSYS2 ucrt64 directory.")
    endif()
    set(CMAKE_SYSTEM_NAME Windows)
    set(CMAKE_SYSTEM_PROCESSOR x86_64)
    set(CMAKE_C_COMPILER x86_64-w64-mingw32-gcc)
    set(CMAKE_CXX_COMPILER x86_64-w64-mingw32-g++)
    set(CMAKE_RC_COMPILER x86_64-w64-mingw32-windres)

    # Run the build tools on the host. Resolve headers, libraries and package
    # configurations against the target installation, including in try_compile.
    set(CMAKE_FIND_ROOT_PATH "${PDF4QT_UCRT64_ROOT}")
    set(CMAKE_FIND_ROOT_PATH_MODE_PROGRAM NEVER)
    set(CMAKE_FIND_ROOT_PATH_MODE_LIBRARY ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_INCLUDE ONLY)
    set(CMAKE_FIND_ROOT_PATH_MODE_PACKAGE ONLY)
endif()

list(PREPEND CMAKE_PREFIX_PATH "${PDF4QT_UCRT64_ROOT}")
list(REMOVE_DUPLICATES CMAKE_PREFIX_PATH)
