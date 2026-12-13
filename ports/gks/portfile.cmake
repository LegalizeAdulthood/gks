vcpkg_check_linkage(ONLY_STATIC_LIBRARY)

vcpkg_from_github(
    OUT_SOURCE_PATH SOURCE_PATH
    REPO LegalizeAdulthood/gks
    REF 6b6416623f871f593eb078bf21e140b4a92d09bc
    SHA512 2fb4cf945cbba905a6fc2719140e9882d7fdc7a2db03847176efde5ceb91edaea9a9be4accc14944f560db11f0590e5cc65c702bb549e287c66ecf74ef7a5d4c
)

vcpkg_cmake_configure(
    SOURCE_PATH "${SOURCE_PATH}"
    OPTIONS
        "-DGKS_FEATURES:STRING=${FEATURES}"
        -DVCPKG_MANIFEST_MODE=OFF
        -DBUILD_TESTING=OFF
        -DGKS_BUILD_EXAMPLES=OFF
)
vcpkg_cmake_install()
vcpkg_cmake_config_fixup(CONFIG_PATH lib/cmake/GKS)
file(REMOVE_RECURSE "${CURRENT_PACKAGES_DIR}/debug/include" "${CURRENT_PACKAGES_DIR}/debug/share")
vcpkg_copy_pdbs()
vcpkg_install_copyright(FILE_LIST
    "${CMAKE_CURRENT_LIST_DIR}/third-party-notices.txt"
    "${SOURCE_PATH}/gks/private/gks/courier_metrics.LICENSE")
