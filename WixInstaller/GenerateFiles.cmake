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

# Writes the components of the installed files for the installer (one component for one file):
#
#     cmake -DPACKAGE_DIR=<folder with PDF4QT.exe> -DOUTPUT=<Files.wxs> -P GenerateFiles.cmake
#
# The GUID of a component is derived from the path of its file (version 5), so it is the same in every
# build and version. The components of the 32-bit package (to version 1.7.2) had other GUIDs: a
# component never keeps its GUID, when it moves to the other bitness or folder.
cmake_minimum_required(VERSION 3.20)

set(GUID_NAMESPACE "7B0C6E52-3D0E-4C53-8F2B-9A6B1C5E4D70")

if(NOT EXISTS "${PACKAGE_DIR}/PDF4QT.exe")
    message(FATAL_ERROR "The folder ${PACKAGE_DIR} has no PDF4QT.exe: run cmake --install first.")
endif()

file(GLOB_RECURSE FILES LIST_DIRECTORIES false RELATIVE "${PACKAGE_DIR}" "${PACKAGE_DIR}/*")
list(SORT FILES)

# PDF4QT.exe is in Product.wxs with its registration; the manifest and the pictures are for MSIX
list(FILTER FILES EXCLUDE REGEX "^(PDF4QT\\.exe|AppxManifest\\.xml|assets/.*)$")

# A WiX identifier: letters, digits and _, at most 72 characters; the hash keeps it unique
function(get_identifier RESULT RELATIVE_PATH)
    string(MAKE_C_IDENTIFIER "${RELATIVE_PATH}" IDENTIFIER)
    string(SHA1 HASH "${RELATIVE_PATH}")
    string(SUBSTRING "${IDENTIFIER}" 0 40 IDENTIFIER)
    string(SUBSTRING "${HASH}" 0 12 HASH)
    set(${RESULT} "${IDENTIFIER}_${HASH}" PARENT_SCOPE)
endfunction()

set(COMPONENTS "")
set(DIRECTORIES "")
set(DECLARED_DIRECTORIES "")
foreach(FILE IN LISTS FILES)
    # The directory of the file and its parents, each in its own fragment
    cmake_path(GET FILE PARENT_PATH FILE_DIRECTORY)
    set(DIRECTORY "${FILE_DIRECTORY}")
    while(NOT DIRECTORY STREQUAL "" AND NOT DIRECTORY IN_LIST DECLARED_DIRECTORIES)
        list(APPEND DECLARED_DIRECTORIES "${DIRECTORY}")
        cmake_path(GET DIRECTORY FILENAME NAME)
        cmake_path(GET DIRECTORY PARENT_PATH PARENT)
        get_identifier(DIRECTORY_ID "${DIRECTORY}")
        if(PARENT STREQUAL "")
            set(PARENT_ID INSTALLFOLDER)
        else()
            get_identifier(PARENT_ID "${PARENT}")
            set(PARENT_ID "dir_${PARENT_ID}")
        endif()
        string(APPEND DIRECTORIES
               "  <Fragment>\n"
               "    <DirectoryRef Id=\"${PARENT_ID}\">\n"
               "      <Directory Id=\"dir_${DIRECTORY_ID}\" Name=\"${NAME}\" />\n"
               "    </DirectoryRef>\n"
               "  </Fragment>\n")
        set(DIRECTORY "${PARENT}")
    endwhile()

    if(FILE_DIRECTORY STREQUAL "")
        set(DIRECTORY_ID INSTALLFOLDER)
    else()
        get_identifier(DIRECTORY_ID "${FILE_DIRECTORY}")
        set(DIRECTORY_ID "dir_${DIRECTORY_ID}")
    endif()
    get_identifier(FILE_ID "${FILE}")
    string(UUID GUID NAMESPACE ${GUID_NAMESPACE} NAME "${FILE}" TYPE SHA1 UPPER)
    file(TO_NATIVE_PATH "${PACKAGE_DIR}/${FILE}" SOURCE)
    string(APPEND COMPONENTS
           "      <Component Id=\"cmp_${FILE_ID}\" Directory=\"${DIRECTORY_ID}\" Guid=\"{${GUID}}\">\n"
           "        <File Id=\"fil_${FILE_ID}\" KeyPath=\"yes\" Source=\"${SOURCE}\" />\n"
           "      </Component>\n")
endforeach()

file(WRITE "${OUTPUT}"
     "<?xml version=\"1.0\" encoding=\"UTF-8\"?>\n"
     "<Wix xmlns=\"http://schemas.microsoft.com/wix/2006/wi\">\n"
     "  <Fragment>\n"
     "    <ComponentGroup Id=\"InstalledFiles\">\n"
     "${COMPONENTS}"
     "    </ComponentGroup>\n"
     "  </Fragment>\n"
     "${DIRECTORIES}"
     "</Wix>\n")
list(LENGTH FILES FILE_COUNT)
message(STATUS "Components of ${FILE_COUNT} files written to ${OUTPUT}")
