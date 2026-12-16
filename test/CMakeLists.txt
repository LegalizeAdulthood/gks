find_package(GTest CONFIG REQUIRED)

include(GoogleTest)

enable_language(C)
add_library(test-calcomp-provider SHARED calcomp_provider_fixture.c)
target_include_directories(test-calcomp-provider PRIVATE ../gks/include)
target_compile_definitions(test-calcomp-provider PRIVATE GKS_CALCOMP_BUILD_PROVIDER)
target_compile_features(test-calcomp-provider PRIVATE c_std_99)

add_library(test-calcomp-no-entry SHARED calcomp_provider_fixture.c)
target_include_directories(test-calcomp-no-entry PRIVATE ../gks/include)
target_compile_definitions(test-calcomp-no-entry PRIVATE FIXTURE_NO_ENTRY)
target_compile_features(test-calcomp-no-entry PRIVATE c_std_99)

add_library(test-calcomp-bad-version SHARED calcomp_provider_fixture.c)
target_include_directories(test-calcomp-bad-version PRIVATE ../gks/include)
target_compile_definitions(test-calcomp-bad-version PRIVATE
    GKS_CALCOMP_BUILD_PROVIDER FIXTURE_BAD_VERSION)
target_compile_features(test-calcomp-bad-version PRIVATE c_std_99)

add_library(test-calcomp-provider-alternate SHARED calcomp_provider_alternate.c)
target_include_directories(test-calcomp-provider-alternate PRIVATE ../gks/include)
target_compile_definitions(test-calcomp-provider-alternate PRIVATE GKS_CALCOMP_BUILD_PROVIDER)
target_compile_features(test-calcomp-provider-alternate PRIVATE c_std_99)

add_executable(test-calcomp-provider-abi calcomp_provider_abi.c)
target_include_directories(test-calcomp-provider-abi PRIVATE ../gks/include)
target_link_libraries(test-calcomp-provider-abi PRIVATE test-calcomp-provider)
target_compile_features(test-calcomp-provider-abi PRIVATE c_std_99)
add_test(NAME calcomp-provider-abi COMMAND test-calcomp-provider-abi)

add_executable(test-gks
    test.cpp
    gdp_test.cpp
    dial_input_test.cpp
    hardcopy_test.cpp
    resident_segment_id_test.cpp
    config_compile_test.cpp
    aed1024_test.cpp
    wy370_test.cpp
    hpgl_test.cpp
    ibm7371_test.cpp
    ibm7372_test.cpp
    tek4661_test.cpp
    tek4662_test.cpp
    tek4663_test.cpp
    hp1350a_test.cpp
    postscript_test.cpp
    eps_test.cpp
    pdf_test.cpp
    svg_test.cpp
    png_test.cpp
    mx80_test.cpp
    la34_test.cpp
    wmf_test.cpp
    postscript_test_output.h
    calcomp81_test.cpp
    calcomp1043gt_test.cpp
    calcomp_drum_test.cpp
    calcomp_provider_test.cpp
    calcomp_parallel_test.cpp
    ../examples/calcomp_ppdev/calcomp_parallel.cpp
    aed512_test.cpp
    aed767_test.cpp
    regis_graphics_test.cpp
    regis_input_test.cpp
    tek_native_input_test.cpp
    tek4014_echo_test.cpp
    tek4014_test.cpp
    tek_coordinates_test.cpp
    tek4115_test.cpp
    tek4116_test.cpp
    terminal_capture.h
    terminal_preserve_test.cpp
    hp2393a_test.cpp
    hp2627a_test.cpp
    hp2648a_test.cpp
    hp_test_stream.h
    whizzard_test.cpp
    workstation_test_support.h
    error.h
    error.cpp
    gkcl_test.cpp
    gkop_test.cpp
    wsop_test.cpp
    wsac_test.cpp
    TestGKSOpen.h TestGKSOpen.cpp
    TestWSOpen.h TestWSOpen.cpp
    )
set_property(SOURCE calcomp_parallel_test.cpp ../examples/calcomp_ppdev/calcomp_parallel.cpp
    APPEND PROPERTY INCLUDE_DIRECTORIES
    "${CMAKE_CURRENT_SOURCE_DIR}/../examples/calcomp_ppdev")
target_include_directories(test-gks PRIVATE . ../gks/private)
target_link_libraries(test-gks PUBLIC gks GTest::gtest_main)
target_folder(test-gks "Tests")
add_dependencies(test-gks test-calcomp-provider test-calcomp-no-entry
    test-calcomp-bad-version test-calcomp-provider-alternate)
set_property(SOURCE calcomp_provider_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS
    GKS_TEST_CALCOMP_ALTERNATE="$<TARGET_FILE:test-calcomp-provider-alternate>")
target_compile_definitions(test-gks PRIVATE
    GKS_TEST_CALCOMP_PROVIDER="$<TARGET_FILE:test-calcomp-provider>"
    GKS_TEST_CALCOMP_NO_ENTRY="$<TARGET_FILE:test-calcomp-no-entry>"
    GKS_TEST_CALCOMP_BAD_VERSION="$<TARGET_FILE:test-calcomp-bad-version>")

if(GKS_ENABLE_PDF_FLATE)
    set_source_files_properties(pdf_test.cpp PROPERTIES COMPILE_DEFINITIONS GKS_HAVE_PDF_FLATE)
    target_link_libraries(test-gks PRIVATE ZLIB::ZLIB)
endif()

if(GKS_ENABLE_SVG_PNG)
    set_source_files_properties(test.cpp svg_test.cpp png_test.cpp PROPERTIES COMPILE_DEFINITIONS GKS_HAVE_SVG_PNG)
    target_link_libraries(test-gks PRIVATE PNG::PNG)
endif()

target_sources(test-gks PRIVATE cgm_test.cpp cgm_input_test.cpp cgm_input_fixture.h drawing_input_test.cpp)
if(MSVC)
    # Debug instantiations of cgm::Element exceed the default COFF section limit.
    set_property(SOURCE cgm_input_test.cpp APPEND PROPERTY COMPILE_OPTIONS /bigobj)
endif()
target_link_libraries(test-gks PRIVATE cgm::cgm)

if(GKS_ENABLE_DIRECT2D)
    set_property(SOURCE test.cpp config_compile_test.cpp APPEND PROPERTY COMPILE_DEFINITIONS GKS_HAVE_DIRECT2D)
    target_sources(test-gks PRIVATE direct2d_test.cpp)
endif()

gtest_discover_tests(test-gks)

add_executable(test-gks-valuator valuator_test.cpp xinput_dial_test.cpp
    xinput_mapping_test.cpp xinput_motion_test.cpp xinput_legacy_motion_test.cpp
    hp_dial_audit_test.cpp TestGKSOpen.cpp error.cpp)
target_include_directories(test-gks-valuator PRIVATE . ../gks/private)
target_link_libraries(test-gks-valuator PRIVATE gks GTest::gtest_main)
target_folder(test-gks-valuator "Tests")
gtest_discover_tests(test-gks-valuator)

add_executable(test-gks-motion
    segment_motion_test.cpp motion_footprint_test.cpp TestGKSOpen.cpp error.cpp)
target_include_directories(test-gks-motion PRIVATE . ../gks/private)
target_link_libraries(test-gks-motion PRIVATE gks GTest::gtest_main)
target_folder(test-gks-motion "Tests")
gtest_discover_tests(test-gks-motion)

add_executable(test-gks-tek402x tek402x_test.cpp TestGKSOpen.cpp error.cpp)
target_include_directories(test-gks-tek402x PRIVATE . ../gks/private)
target_link_libraries(test-gks-tek402x PRIVATE gks GTest::gtest_main)
target_folder(test-gks-tek402x "Tests")
gtest_discover_tests(test-gks-tek402x)

add_executable(test-gks-opengl opengl_test.cpp TestGKSOpen.cpp error.cpp)
target_include_directories(test-gks-opengl PRIVATE . ../gks/private)
target_link_libraries(test-gks-opengl PRIVATE gks GTest::gtest_main)
target_folder(test-gks-opengl "Tests")
if("opengl" IN_LIST VCPKG_MANIFEST_FEATURES)
    target_compile_definitions(test-gks-opengl PRIVATE GKS_TEST_OPENGL)
endif()
if(GKS_ENABLE_OPENGL)
    target_link_libraries(test-gks-opengl PRIVATE glfw)
    if(GKS_ENABLE_OUTLINE_FONTS)
        target_compile_definitions(test-gks-opengl PRIVATE
            GKS_OUTLINE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/outline_fixtures")
    endif()
    target_include_directories(test-gks-opengl PRIVATE "${GKS_OPENGL_HEADERS}")
endif()
gtest_discover_tests(test-gks-opengl
    PROPERTIES RESOURCE_LOCK gks_opengl_display TIMEOUT 30)

add_executable(test-gks-outline-fonts outline_font_test.cpp TestGKSOpen.cpp error.cpp)
target_include_directories(test-gks-outline-fonts PRIVATE . ../gks/private)
target_compile_definitions(test-gks-outline-fonts PRIVATE
    GKS_OUTLINE_FIXTURES="${CMAKE_CURRENT_SOURCE_DIR}/outline_fixtures")
target_link_libraries(test-gks-outline-fonts PRIVATE gks GTest::gtest_main)
if(GKS_ENABLE_SVG_PNG)
    target_compile_definitions(test-gks-outline-fonts PRIVATE GKS_HAVE_SVG_PNG)
    target_link_libraries(test-gks-outline-fonts PRIVATE PNG::PNG)
endif()
target_folder(test-gks-outline-fonts "Tests")
gtest_discover_tests(test-gks-outline-fonts)

if(GKS_ENABLE_HERSHEY_FONTS)
    add_executable(test-gks-hershey hershey_test.cpp)
    target_link_libraries(test-gks-hershey PRIVATE gks gks-error)
    target_folder(test-gks-hershey "Tests")

    foreach(mode embedded geometry extents override)
        add_test(NAME gks-hershey-${mode}
            COMMAND ${CMAKE_COMMAND}
                "-DPROBE=$<TARGET_FILE:test-gks-hershey>"
                "-DOUTPUT_BASE=${CMAKE_CURRENT_BINARY_DIR}/hershey-${mode}"
                "-DREFERENCE_DIR=${hershey-fonts_DATA_DIR}"
                "-DMODE=${mode}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_hershey.cmake")
    endforeach()
endif()

if(GKS_ENABLE_X11)
    target_compile_definitions(test-gks PRIVATE GKS_HAVE_X11)

    add_executable(test-gks-x11 x11_test.cpp x11_dial_devices_test.cpp x11_dials_test.cpp
        TestGKSOpen.cpp error.cpp)
    target_include_directories(test-gks-x11 PRIVATE . ../gks/private)
    target_compile_definitions(test-gks-x11 PRIVATE
        $<$<BOOL:${GKS_HAVE_XINPUT1}>:GKS_HAVE_XINPUT1>
        $<$<BOOL:${GKS_HAVE_XINPUT2}>:GKS_HAVE_XINPUT2>)
    target_link_libraries(test-gks-x11 PRIVATE gks GTest::gtest_main X11::X11 X11::Xi)
    target_folder(test-gks-x11 "Tests")
    add_test(NAME gks-x11 COMMAND test-gks-x11)
    set_tests_properties(gks-x11 PROPERTIES SKIP_REGULAR_EXPRESSION "No X11 display")
endif()

if(GKS_ENABLE_WIN32)
    target_compile_definitions(test-gks PRIVATE GKS_HAVE_WIN32)
    target_link_libraries(test-gks PRIVATE gdiplus)

    add_executable(test-gks-win32 win32_test.cpp TestGKSOpen.cpp error.cpp)
    target_include_directories(test-gks-win32 PRIVATE . ../gks/private)
    target_link_libraries(test-gks-win32 PRIVATE gks GTest::gtest_main gdi32 user32)
    target_folder(test-gks-win32 "Tests")
    add_test(NAME gks-win32 COMMAND test-gks-win32)
endif()
