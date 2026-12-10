cmake_minimum_required(VERSION 3.15)
project(hershey-fonts LANGUAGES C)

include(CMakePackageConfigHelpers)

add_library(hersheyfont STATIC libhersheyfont/hersheyfont.c)
target_compile_features(hersheyfont PRIVATE c_std_99)
target_compile_definitions(hersheyfont PRIVATE HERSHEY_FONTS_DIR="./share/hershey-fonts")
target_include_directories(hersheyfont PUBLIC
    $<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/libhersheyfont>
    $<INSTALL_INTERFACE:include>)

set(font_data_dir "share/hershey-fonts")
configure_package_config_file(hershey-fonts-config.cmake.in hershey-fonts-config.cmake
    INSTALL_DESTINATION "${font_data_dir}" PATH_VARS font_data_dir)

install(TARGETS hersheyfont EXPORT hershey-fonts-targets ARCHIVE DESTINATION lib)
install(EXPORT hershey-fonts-targets NAMESPACE hershey-fonts:: DESTINATION "${font_data_dir}")
install(FILES libhersheyfont/hersheyfont.h DESTINATION include)
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/hershey-fonts-config.cmake"
    DESTINATION "${font_data_dir}")
