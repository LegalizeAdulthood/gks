vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO LegalizeAdulthood/cgm
    REF "v${VERSION}"
    SHA512 62a4ee969e40a24989e6e5a0c3d344c5f9f5346a4f8c1390fc275a29b981cf7256e4b343781ecc53be59a7759ee096de8678d5fcf191b6fb57d3fad632be3387
)

configure_file("${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" "${SOURCE_PATH}/CMakeLists.txt" COPYONLY)
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}")
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/cgm)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include")
vcpkg_install_copyright(FILE_LIST "${CMAKE_CURRENT_LIST_DIR}/GR-COPYING"
    "${SOURCE_PATH}/ReadMe.md")
