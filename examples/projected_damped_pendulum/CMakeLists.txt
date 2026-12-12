gks_example(projected_damped_pendulum projected_damped_pendulum.cpp "t = 1.00 s"
    "-DARGUMENTS=25" "-DCOUNT_PATTERN=<path d=" -DCOUNT=13)

if(BUILD_TESTING)
    add_test(NAME example-projected_damped_pendulum-comparison
        COMMAND ${CMAKE_COMMAND}
            "-DPROGRAM=$<TARGET_FILE:projected_damped_pendulum>"
            "-DPLANAR=$<TARGET_FILE:planar_damped_pendulum>"
            "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/comparison.svg"
            "-DCHECK_SVG=${gks_example_common}/check_svg.cmake"
            -P "${CMAKE_CURRENT_SOURCE_DIR}/compare_frames.cmake")
endif()
