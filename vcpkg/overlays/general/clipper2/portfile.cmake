if(VCPKG_TARGET_IS_WINDOWS)
    vcpkg_check_linkage(ONLY_STATIC_LIBRARY)
endif()

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO AngusJohnson/Clipper2
    REF "Clipper2_${VERSION}"
    SHA512 ce753ae3752b7516a9e0cb23c9788d9533c204819d5451ee50cf3b69a06e24165fa9f5270781764c036ad597eef83cf80532a5bebce5c96f5230179dc3ed499a
    HEAD_REF main
    PATCHES
        # Clipper64::Execute of 2.0.1 never returns for some thin self-crossing shapes. Fixed
        # upstream after 2.0.1 (commit 4da1564), the Flatpak manifest has the same change by sed.
        fix-endless-loop.patch
)

# Clipper2 2.0.1 reads an uninitialized error code in Triangulate(), GCC 11 reports it
# as maybe-uninitialized and Clipper2 builds with -Werror on non-MSVC compilers.
# Fixed upstream after 2.0.1 ("fixed uninitialized variable error (#1052)"), remove
# this overlay once vcpkg ships a newer version.
vcpkg_replace_string("${SOURCE_PATH}/CPP/Clipper2Lib/src/clipper.triangulation.cpp"
    "int ec;"
    "int ec = 0;"
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}/CPP"
    DISABLE_PARALLEL_CONFIGURE
    OPTIONS
        -DCLIPPER2_EXAMPLES=OFF
        -DCLIPPER2_TESTS=OFF
        -DCLIPPER2_UTILS=ON
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH "lib/cmake/${PORT}")
vcpkg_fixup_pkgconfig()

file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")

vcpkg_install_copyright(FILE_LIST "${SOURCE_PATH}/LICENSE")
file(INSTALL "${CMAKE_CURRENT_LIST_DIR}/usage" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}")
