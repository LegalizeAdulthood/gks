function(gks_example_svg_test name target expected)
    if(BUILD_TESTING)
        add_test(NAME example-${name}
            COMMAND ${CMAKE_COMMAND}
                "-DPROGRAM=$<TARGET_FILE:${target}>"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/${name}.svg"
                "-DEXPECTED=${expected}" ${ARGN}
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_svg.cmake")
    endif()
endfunction()

function(gks_example name source expected)
    add_executable(${name} ${source})
    target_include_directories(${name} PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
    target_link_libraries(${name} PRIVATE gks-error)
    target_folder(${name} "Examples")
    if(NOT expected STREQUAL "")
        gks_example_svg_test(${name} ${name} "${expected}" ${ARGN})
    endif()
endfunction()

gks_example(bubble_sort bubble_sort.cpp "<circle" "-DCOUNT_PATTERN=<circle" -DCOUNT=12)
gks_example(analog_clock analog_clock.cpp "<circle")
gks_example(towers_of_hanoi towers_of_hanoi.cpp "fill=\"#e[0-9a-f]+")
gks_example(metafile_viewer metafile_viewer/metafile_viewer.cpp "")
foreach(sample
        "dxf/chevron.dxf"
        "svg/chevron.svg"
        "cgm-binary/binary.cgm"
        "cgm-text/clear-text.cgm"
        "gksm/chevron.gksm")
    string(REPLACE "/" ";" fields "${sample}")
    list(GET fields 0 format)
    list(GET fields 1 filename)
    gks_example_svg_test(metafile_viewer-${format} metafile_viewer "<path d=\"M"
        "-DINPUT_FORMAT=${format}"
        "-DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/metafile_viewer/samples/${filename}")
endforeach()
gks_example(usa_map usa_map.cpp "<path" "-DCOUNT_PATTERN=<path" -DCOUNT=171)
gks_example(hardware_illustrations hardware_illustrations.cpp "Plotter Workstation Group")
gks_example_svg_test(hardware_illustrations-printer hardware_illustrations
    ">Line printer<" "-DARGUMENTS=Printer")
gks_example_svg_test(hardware_illustrations-ramtek hardware_illustrations
    ">Ramtek display<" "-DARGUMENTS=Ramtek")
gks_example_svg_test(hardware_illustrations-hp9000 hardware_illustrations
    ">HP 9000<" "-DARGUMENTS=HP 9000")
gks_example(sled_picture_editor sled_picture_editor.cpp "SLED picture editor")
gks_example(gks_exhibition gks_exhibition.cpp "<image|shape-rendering=\"crispEdges\"")
gks_example_svg_test(gks_exhibition-car gks_exhibition "Car illustration" "-DARGUMENTS=Car")
gks_example_svg_test(gks_exhibition-draw gks_exhibition "stroke-width=\"2\"" "-DARGUMENTS=Draw")
gks_example_svg_test(gks_exhibition-cell-studies gks_exhibition
    "20 by 20 cells" "-DARGUMENTS=Cells"
    "-DCOUNT_PATTERN=<(image |g shape-rendering=\"crispEdges\")" -DCOUNT=3)
gks_example(board_picking board_picking.cpp "<path d=\"M250 282[.]5")
