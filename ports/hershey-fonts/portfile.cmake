vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO LegalizeAdulthood/hershey-fonts
    REF 1356bf2f83d380fcef68c887e88675eb9d445d86
    SHA512 307bc65e38ae84058c5e00709f9b60ffe039cf328dba1a0fc50880dea9cc9179484ba9df3e446e8ea5a447ed17eb6e4b0f62d707b953051e54958b91bfe843e4
    PATCHES portable-loader.patch
)

configure_file("${CMAKE_CURRENT_LIST_DIR}/CMakeLists.txt" "${SOURCE_PATH}/CMakeLists.txt" COPYONLY)
configure_file("${CMAKE_CURRENT_LIST_DIR}/hershey-fonts-config.cmake.in"
    "${SOURCE_PATH}/hershey-fonts-config.cmake.in" COPYONLY)
vcpkg_cmake_configure(SOURCE_PATH "${SOURCE_PATH}")
vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")

file(INSTALL "${SOURCE_PATH}/hershey-fonts/" DESTINATION "${CURRENT_PACKAGES_DIR}/share/${PORT}"
    FILES_MATCHING PATTERN "*.jhf")
vcpkg_install_copyright(FILE_LIST
    "${SOURCE_PATH}/COPYING"
    "${SOURCE_PATH}/README.md"
    "${SOURCE_PATH}/hershey-fonts.notes"
    "${SOURCE_PATH}/hershey-fonts/hershey.txt"
    "${SOURCE_PATH}/AUTHORS")
