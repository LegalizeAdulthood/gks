cmake_minimum_required(VERSION 3.15)
project(GKSPackageTest LANGUAGES C CXX)
set(CMAKE_C_STANDARD 99)
set(CMAKE_C_STANDARD_REQUIRED ON)

find_package(GKS 1 CONFIG REQUIRED)

enable_testing()
option(GKS_PACKAGE_TEST_DEFAULT_FEATURES
    "Test PNG and Hershey support from the default overlay features" "${VCPKG_MANIFEST_MODE}")

add_executable(package-render draw_picture.c)
target_link_libraries(package-render PRIVATE GKS::gks GKS::gks-error)
function(gks_test_render mode extension)
    add_test(NAME package-${mode}
        COMMAND "${CMAKE_COMMAND}"
            "-DPROGRAM=$<TARGET_FILE:package-render>"
            "-DMODE=${mode}"
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${mode}-$<CONFIG>.${extension}"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/check_picture.cmake")
endfunction()

gks_test_render(svg svg)
if(GKS_PACKAGE_TEST_DEFAULT_FEATURES)
    gks_test_render(png png)
    gks_test_render(hershey svg)
endif()

add_executable(package-custom-error custom_error.c)
target_link_libraries(package-custom-error PRIVATE GKS::gks)
add_test(NAME package-custom-error COMMAND package-custom-error)

foreach(platform IN ITEMS win32 x11)
    if(platform IN_LIST VCPKG_MANIFEST_FEATURES)
        string(TOUPPER "${platform}" platform_define)
        add_executable(package-${platform} check_platform.c)
        target_compile_definitions(package-${platform} PRIVATE GKS_PACKAGE_${platform_define})
        target_link_libraries(package-${platform} PRIVATE GKS::gks GKS::gks-error)
        add_test(NAME package-${platform} COMMAND package-${platform})
    endif()
endforeach()
