gks_example(metafile_viewer metafile_viewer.cpp "")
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
        "-DINPUT_FILE=${CMAKE_CURRENT_SOURCE_DIR}/samples/${filename}")
endforeach()
