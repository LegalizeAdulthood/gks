cmake_minimum_required(VERSION 3.15 FATAL_ERROR)

set(GKS_PROJECT_NAME "GKS" CACHE STRING "Project name for IDEs")
project(${GKS_PROJECT_NAME} VERSION 1.0.0 LANGUAGES CXX)

list(APPEND CMAKE_MODULE_PATH "${CMAKE_CURRENT_SOURCE_DIR}/cmake")
include(misc_target)
include(set_cxx_standard)
include(target_folder)

include(CTest)
include(GNUInstallDirs)
option(GKS_BUILD_EXAMPLES "Build the GKS examples" OFF)

# An explicit list lets package builds select features from preinstalled dependencies.
if(DEFINED GKS_FEATURES)
    set(gks_features "${GKS_FEATURES}")
else()
    set(gks_features "${VCPKG_MANIFEST_FEATURES}")
    # vcpkg installs the manifest defaults without listing them in its feature list.
    if(NOT VCPKG_MANIFEST_NO_DEFAULT_FEATURES)
        list(APPEND gks_features svg-png hershey-fonts)
    endif()
endif()

set(GKS_ENABLE_X11 OFF)
if("x11" IN_LIST gks_features)
    set(GKS_ENABLE_X11 ON)
    find_package(X11 REQUIRED COMPONENTS Xrender Xi)
    include(CheckCXXSymbolExists)
    include(CMakePushCheckState)
    cmake_push_check_state(RESET)
    set(CMAKE_REQUIRED_LIBRARIES X11::Xi X11::X11)
    check_cxx_symbol_exists(XGetExtensionVersion "X11/Xlib.h;X11/extensions/XInput.h" GKS_HAVE_XINPUT1)
    check_cxx_symbol_exists(XIQueryVersion "X11/Xlib.h;X11/extensions/XInput2.h" GKS_HAVE_XINPUT2)
    cmake_pop_check_state()
endif()

set(GKS_ENABLE_WIN32 OFF)
if("win32" IN_LIST gks_features)
    if(NOT WIN32)
        message(FATAL_ERROR "The win32 feature requires a Windows target")
    endif()
    set(GKS_ENABLE_WIN32 ON)
endif()

set(GKS_ENABLE_DIRECT2D OFF)
if("direct2d" IN_LIST gks_features)
    if(NOT WIN32 OR CMAKE_SYSTEM_NAME STREQUAL "WindowsStore")
        message(FATAL_ERROR "The direct2d feature requires a Windows desktop target")
    endif()
    set(GKS_ENABLE_DIRECT2D ON)
endif()

set(GKS_ENABLE_OPENGL OFF)
if("opengl" IN_LIST gks_features)
    if(NOT CMAKE_SYSTEM_NAME MATCHES "^(Windows|Linux)$")
        message(FATAL_ERROR "The opengl feature requires desktop Windows or Linux")
    endif()
    find_package(glfw3 CONFIG REQUIRED)
    find_path(GKS_OPENGL_HEADERS NAMES GL/glcorearb.h)
    if(NOT GKS_OPENGL_HEADERS)
        message(FATAL_ERROR "The opengl feature requires the Khronos OpenGL headers")
    endif()
    set(GKS_ENABLE_OPENGL ON)
endif()

set(GKS_ENABLE_PDF_FLATE OFF)
if("pdf-flate" IN_LIST gks_features)
    set(GKS_ENABLE_PDF_FLATE ON)
    find_package(ZLIB REQUIRED)
endif()

set(GKS_ENABLE_SVG_PNG OFF)
if("svg-png" IN_LIST gks_features)
    set(GKS_ENABLE_SVG_PNG ON)
    find_package(PNG REQUIRED)
    find_package(PkgConfig REQUIRED)
    include(GKSFindCairo)
    gks_find_cairo()
    if(NOT TARGET GKS::Cairo)
        message(FATAL_ERROR "The svg-png feature requires Cairo")
    endif()
endif()

set(GKS_ENABLE_HERSHEY_FONTS OFF)
if("hershey-fonts" IN_LIST gks_features)
    set(GKS_ENABLE_HERSHEY_FONTS ON)
    find_package(hershey-fonts CONFIG REQUIRED)
endif()

set(GKS_ENABLE_OUTLINE_FONTS OFF)
if("outline-fonts" IN_LIST gks_features)
    set(GKS_ENABLE_OUTLINE_FONTS ON)
    find_package(Freetype REQUIRED)
endif()

find_package(cgm CONFIG REQUIRED)
find_package(tinyxml2 CONFIG REQUIRED)
find_package(unofficial-libtess2 CONFIG REQUIRED)

set_cxx_standard(17)

add_subdirectory(gks)
if(GKS_BUILD_EXAMPLES)
    add_subdirectory(examples)
endif()
if(BUILD_TESTING)
    add_subdirectory(test)
endif()

include(CMakePackageConfigHelpers)
set(gks_package_dir "${CMAKE_INSTALL_LIBDIR}/cmake/GKS")
configure_package_config_file(cmake/GKSConfig.cmake.in GKSConfig.cmake
    INSTALL_DESTINATION "${gks_package_dir}")
write_basic_package_version_file(GKSConfigVersion.cmake
    VERSION "${PROJECT_VERSION}" COMPATIBILITY SameMajorVersion)
install(EXPORT GKSTargets NAMESPACE GKS:: DESTINATION "${gks_package_dir}")
install(FILES
    "${CMAKE_CURRENT_BINARY_DIR}/GKSConfig.cmake"
    "${CMAKE_CURRENT_BINARY_DIR}/GKSConfigVersion.cmake"
    cmake/GKSFindCairo.cmake
    DESTINATION "${gks_package_dir}")

misc_target(FILES
    "CMakePresets.json"
    "ReadMe.md"
)
misc_group_sources("CMake Scripts" FILES
    "cmake/misc_target.cmake"
    "cmake/set_cxx_standard.cmake"
    "cmake/target_folder.cmake")
misc_group_sources("Editing" FILES
    ".clang-format"
    ".editorconfig")
misc_group_sources("Git" FILES
    ".gitignore"
    ".gitmodules")
misc_group_sources("GitHub" FILES
    ".github/workflows/cmake.yml")
misc_group_sources("VcPkg" FILES
    "vcpkg.json")
