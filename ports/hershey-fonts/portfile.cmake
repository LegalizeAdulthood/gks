vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO LegalizeAdulthood/hershey-fonts
    REF 8d08c505ce7cf9e4910bc440f7c93ca54a1162d7
    SHA512 83e86bd2a13d654b2e5d7572581e49df091a216c782daf8c321d78c0fe58cbf0055a87d912495e5ba8e6ee4224c1c5f74eb0045dcaf6b4d1a335fe8ce82c0c74
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        -DBUILD_TESTING=OFF
        -DHERSHEY_FONTS_BUILD_TOOLS=OFF
        -DHERSHEY_FONTS_INSTALL_CPS=OFF
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup()
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")

vcpkg_install_copyright(FILE_LIST
    "${SOURCE_PATH}/COPYING"
    "${SOURCE_PATH}/README.md"
    "${SOURCE_PATH}/hershey-fonts.notes"
    "${SOURCE_PATH}/hershey-fonts/hershey.txt"
    "${SOURCE_PATH}/AUTHORS")
