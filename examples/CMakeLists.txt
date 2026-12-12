function(gks_example name source expected)
    add_executable(${name} ${source})
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${name} PRIVATE gks-error)
    target_folder(${name} "Examples")
    if(BUILD_TESTING)
        add_test(NAME example-${name}
            COMMAND ${CMAKE_COMMAND}
                "-DPROGRAM=$<TARGET_FILE:${name}>"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${name}.svg"
                "-DEXPECTED=${expected}" ${ARGN}
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_svg.cmake")
    endif()
endfunction()

gks_example(bubble_sort bubble_sort.cpp "<circle" "-DCOUNT_PATTERN=<circle" -DCOUNT=12)
gks_example(analog_clock analog_clock.cpp "<circle")
gks_example(towers_of_hanoi towers_of_hanoi.cpp "fill=\"#e[0-9a-f]+")
