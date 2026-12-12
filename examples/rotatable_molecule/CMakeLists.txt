gks_example(rotatable_molecule rotatable_molecule.cpp "")

if(BUILD_TESTING)
    foreach(check geometry rotation)
        add_test(NAME example-rotatable_molecule-${check}
            COMMAND ${CMAKE_COMMAND}
                "-DPROGRAM=$<TARGET_FILE:rotatable_molecule>"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${check}.svg"
                "-DXYZ=${CMAKE_CURRENT_SOURCE_DIR}/methane.xyz"
                "-DCHECK=${check}"
                "-DCHECK_SVG=${gks_example_common}/check_svg.cmake"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_molecule.cmake")
    endforeach()
endif()
