cmake_minimum_required(VERSION 3.15)
project(GKSPackageTest LANGUAGES C CXX)

find_package(GKS 1 CONFIG REQUIRED)

enable_testing()

add_executable(package-svg draw_svg.c)
target_link_libraries(package-svg PRIVATE GKS::gks GKS::gks-error)
add_test(NAME package-svg
    COMMAND "${CMAKE_COMMAND}"
        "-DPROGRAM=$<TARGET_FILE:package-svg>"
        "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/package-$<CONFIG>.svg"
        -P "${CMAKE_CURRENT_SOURCE_DIR}/check_svg.cmake")

add_executable(package-custom-error custom_error.c)
target_link_libraries(package-custom-error PRIVATE GKS::gks)
add_test(NAME package-custom-error COMMAND package-custom-error)
