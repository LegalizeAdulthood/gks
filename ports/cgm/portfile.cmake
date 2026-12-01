vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO LegalizeAdulthood/cgm
    REF e6fcd4a4e8ded693be48ffee14eeff924650b352 # v1.0.0
    SHA512 66fb71751396f0f33807e1d8f8403c4ddab4349c015d4289c0c73712ec5449f531aca9871a3d07997e274a137146c6d20cc0dbcf4b447aaf335bc019329638d4
)

configure_file("${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" "${SOURCE_PATH}/CMakeLists.txt" COPYONLY)
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}")
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/cgm)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${CMAKE_CURRENT_LIST_DIR}/GR-COPYING"
    "${SOURCE_PATH}/ReadMe.md")
