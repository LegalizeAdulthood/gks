gks_example(ship_segment_priorities ship_segment_priorities.cpp "")

if(BUILD_TESTING)
    foreach(stage before after)
        add_test(NAME example-ship_segment_priorities-${stage}
            COMMAND ${CMAKE_COMMAND}
                "-DPROGRAM=$<TARGET_FILE:ship_segment_priorities>"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${stage}.svg"
                "-DEXPECTED=Ship segment priorities"
                "-DARGUMENTS=${stage}"
                "-DSTAGE=${stage}"
                "-DCHECK_SVG=${gks_example_common}/check_svg.cmake"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_layers.cmake")
    endforeach()
endif()
