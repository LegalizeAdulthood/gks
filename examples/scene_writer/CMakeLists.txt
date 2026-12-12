gks_example(scene_writer scene_writer.cpp "")

if(BUILD_TESTING)
    function(check_written_scene format extension signature binary replay)
        add_test(NAME example-scene_writer-${format}
            COMMAND ${CMAKE_COMMAND}
                "-DWRITER=$<TARGET_FILE:scene_writer>"
                "-DVIEWER=$<TARGET_FILE:metafile_viewer>"
                "-DOUTPUT=${CMAKE_CURRENT_BINARY_DIR}/scene-${format}.${extension}"
                "-DDISPLAY=${CMAKE_CURRENT_BINARY_DIR}/display-${format}.svg"
                "-DFORMAT=${format}"
                "-DSIGNATURE=${signature}"
                "-DBINARY=${binary}"
                "-DREPLAY=${replay}"
                -P "${CMAKE_CURRENT_SOURCE_DIR}/check_scene.cmake")
    endfunction()

    check_written_scene(cgm-binary cgm "^002403474b53" TRUE TRUE)
    check_written_scene(cgm-text cgm "^BegMF" FALSE TRUE)
    check_written_scene(gksm gksm "^GKSM GKS 1" FALSE TRUE)
    check_written_scene(svg svg "^<[?]xml" FALSE FALSE)
    check_written_scene(pdf pdf "^%PDF-" FALSE FALSE)
    check_written_scene(ps ps "^%!PS-Adobe-3.0[\r\n]" FALSE FALSE)
    check_written_scene(eps eps "^%!PS-Adobe-3.0 EPSF-" FALSE FALSE)
    check_written_scene(hpgl hpgl "^IN;PU;PA;" FALSE FALSE)
    if(GKS_ENABLE_WIN32)
        check_written_scene(wmf wmf "^d7cdc69a" TRUE FALSE)
    endif()
endif()
