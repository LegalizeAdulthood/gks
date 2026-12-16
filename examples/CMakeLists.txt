set(gks_example_common "${CMAKE_CURRENT_SOURCE_DIR}/common")
set(gks_example_output "${CMAKE_CURRENT_BINARY_DIR}")

function(gks_example_svg_test name target expected)
    if(BUILD_TESTING)
        add_test(NAME example-${name}
            COMMAND ${CMAKE_COMMAND}
                "-DPROGRAM=$<TARGET_FILE:${target}>"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${name}.svg"
                "-DEXPECTED=${expected}" ${ARGN}
                -P "${gks_example_common}/check_svg.cmake")
    endif()
endfunction()

function(gks_example name source expected)
    add_executable(${name} ${source})
    target_include_directories(${name} PRIVATE "${gks_example_common}")
    target_link_libraries(${name} PRIVATE gks gks-error)
    set_target_properties(${name} PROPERTIES RUNTIME_OUTPUT_DIRECTORY "${gks_example_output}")
    target_folder(${name} "Examples")
    if(NOT expected STREQUAL "")
        gks_example_svg_test(${name} ${name} "${expected}" ${ARGN})
    endif()
endfunction()

add_subdirectory(bubble_sort)
add_subdirectory(analog_clock)
add_subdirectory(towers_of_hanoi)
add_subdirectory(metafile_viewer)
add_subdirectory(usa_map)
add_subdirectory(hardware_illustrations)
add_subdirectory(sled_picture_editor)
add_subdirectory(gks_exhibition)
add_subdirectory(board_picking)
add_subdirectory(roman_clock)
add_subdirectory(stroke_markers)
add_subdirectory(ship_viewports)
add_subdirectory(ship_segment_priorities)
add_subdirectory(scene_writer)
add_subdirectory(planar_double_pendulum)
add_subdirectory(projected_double_pendulum)
add_subdirectory(rotatable_molecule)
add_subdirectory(planar_damped_pendulum)
add_subdirectory(projected_damped_pendulum)

if(GKS_ENABLE_X11)
    add_subdirectory(nine_dials)
endif()
