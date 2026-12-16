add_library(gks
    include/gks/gks.h
    include/gks/gdp_extensions.h
    include/gks/gkserror.h
    include/gks/hershey_fonts.h
    include/gks/outline_fonts.h
    include/gks/tek.h
    include/gks/whizzard1645.h
    include/gks/calcomp_provider.h
    aed512.cpp
    private/gks/aed512.h
    character_terminal.cpp
    private/gks/dial_input.h
    hp1350a.cpp
    hp1350a_serial.cpp
    private/gks/hp1350a.h
    private/gks/hp1350a_serial.h
    private/gks/printer_serial.h
    hp2393a.cpp
    hp2623a.cpp
    hp2648a.cpp
    hpgl.cpp
    calcomp81.cpp
    private/gks/calcomp81.h
    include/gks/calcomp81_text.h
    calcomp_drum.cpp
    calcomp_amsterdam.cpp
    private/gks/calcomp_amsterdam.h
    calcomp_provider.cpp
    private/gks/calcomp_drum.h
    calcomp1043gt.cpp
    private/gks/calcomp1043gt.h
    private/gks/plotter_capture.h
    tek4661.cpp
    private/gks/tek4661.h
    tek4662.cpp
    tek4663.cpp
    private/gks/tek4663.h
    private/gks/tek4663_serial.h
    include/gks/tek4663_alpha.h
    tek4663_serial.cpp
    private/gks/postscript.h
    postscript.cpp
    file_output.cpp
    private/gks/file_output.h
    private/gks/file_page_geometry.h
    pdf.cpp
    outline_font.cpp
    outline_path.cpp
    contour_fill.cpp
    private/gks/outline_font.h
    private/gks/outline_path.h
    private/gks/contour_fill.h
    svg.cpp
    svg_input.cpp
    svg_input_geometry.cpp
    private/gks/svg_input_geometry.h
    drawing_input.cpp
    dxf_input.cpp
    private/gks/drawing_input.h
    png_codec.cpp
    png_workstation.cpp
    raster_picture.cpp
    raster_workstation.cpp
    private/gks/raster_workstation.h
    mx80.cpp
    la34.cpp
    private/gks/la34.h
    raster_printer_workstation.cpp
    private/gks/raster_printer_workstation.h
    private/gks/mx80.h
    private/gks/raster_picture.h
    private/gks/png_codec.h
    private/gks/png_workstation.h
    private/gks/svg.h
    pdf_writer.cpp
    private/gks/pdf_writer.h
    private/gks/courier_layout.h
    private/gks/file_samples.h
    private/gks/pdf.h
    postscript_bounds.cpp
    private/gks/postscript_bounds.h
    private/gks/courier_metrics.h
    private/gks/courier_metrics.LICENSE
    private/gks/tek4662.h
    private/gks/tek4662_serial.h
    tek4662_serial.cpp
    tek4662_gpib.cpp
    plotter_gpib.cpp
    private/gks/plotter_gpib.h
    private/gks/tek4662_gpib.h
    private/gks/hpgl.h
    private/gks/hp2623a.h
    private/gks/hp2627a.h
    private/gks/hp2393a.h
    private/gks/hp2397a.h
    private/gks/hp_graphics.h
    private/gks/hp_cursor.h
    regis.cpp
    private/gks/regis.h
    regis_capture.cpp
    private/gks/regis_capture.h
    gks.cpp
    gdp.cpp
    private/gks/gdp.h
    marker.cpp
    metafile.cpp
    polyline.cpp
    stroke_text.cpp
    private/gks/stroke_text.h
    private/gks/x11_stroke_fonts.inc
    private/gks/gli_fill_font.inc
    tek4014.cpp
    tek402x.cpp
    tek_color.cpp
    private/gks/character_terminal.h
    whizzard.cpp
    private/gks/whizzard.h
    private/gks/whizzard_wire.h
    private/gks/hp2648a.h
    private/gks/input_queue.h
    private/gks/marker.h
    private/gks/metafile.h
    private/gks/polyline.h
    private/gks/raster_cell.h
    private/gks/raster_pattern.h
    private/gks/tek4014.h
    private/gks/tek402x.h
    private/gks/tek_coordinates.h
    private/gks/tek_gin.h
    private/gks/tek4105.h
    private/gks/tek4111.h
    private/gks/tek4112.h
    private/gks/tek4113.h
    private/gks/tek4114.h
    private/gks/tek4115.h
    private/gks/tek4116.h
    private/gks/tek_parameters.h
    private/gks/tek4205.h
    private/gks/text.h
    private/gks/workstation.h
    private/gks/resident_segment_edit.h
    private/gks/tek_color_open.h
    ../doc/Level_ma.md)
set(GKS_X11 ${GKS_ENABLE_X11})
set(GKS_WIN32 ${GKS_ENABLE_WIN32})
set(GKS_DIRECT2D ${GKS_ENABLE_DIRECT2D})
set(GKS_OPENGL ${GKS_ENABLE_OPENGL})
set(GKS_HERSHEY_FONTS ${GKS_ENABLE_HERSHEY_FONTS})
set(GKS_OUTLINE_FONTS ${GKS_ENABLE_OUTLINE_FONTS})
configure_file(include/gks/config.h.in generated/gks/config.h @ONLY NEWLINE_STYLE CRLF)
target_include_directories(gks
    PUBLIC
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
        "$<BUILD_INTERFACE:${CMAKE_CURRENT_BINARY_DIR}/generated>"
        "$<INSTALL_INTERFACE:${CMAKE_INSTALL_INCLUDEDIR}>"
    PRIVATE private)
target_folder(gks "Libraries")


if(CMAKE_DL_LIBS)
    target_link_libraries(gks PRIVATE ${CMAKE_DL_LIBS})
endif()

if(GKS_ENABLE_X11)
    target_sources(gks PRIVATE x11_workstation.cpp private/gks/x11_workstation.h
        private/gks/x11_pen_input.h private/gks/xinput_version.h
        private/gks/xinput_dial_mapping.h private/gks/x11_dial_devices.h
        private/gks/xinput_dial_motion.h private/gks/x11_dial_raw.h
        private/gks/xinput_legacy_motion.h private/gks/x11_dial_legacy.h
        private/gks/x11_input_errors.h private/gks/x11_dials.h
        private/gks/x11_fill_patterns.inc)
    target_compile_definitions(gks PRIVATE GKS_HAVE_X11
        $<$<BOOL:${GKS_HAVE_XINPUT1}>:GKS_HAVE_XINPUT1>
        $<$<BOOL:${GKS_HAVE_XINPUT2}>:GKS_HAVE_XINPUT2>)
    target_link_libraries(gks PRIVATE X11::X11 X11::Xrender X11::Xi)
endif()

if(GKS_ENABLE_WIN32)
    target_sources(gks PRIVATE win32_workstation.cpp win32_text.cpp wmf.cpp
        wmf_writer.cpp wmf_objects.cpp private/gks/wmf.h private/gks/wmf_writer.h
        private/gks/wmf_objects.h
        private/gks/win32_workstation.h private/gks/win32_text.h
        private/gks/win32_fill_patterns.inc)
    target_compile_definitions(gks PRIVATE GKS_HAVE_WIN32)
    target_link_libraries(gks PRIVATE gdi32 user32)
endif()

if(GKS_ENABLE_WIN32 OR GKS_ENABLE_DIRECT2D)
    target_sources(gks PRIVATE private/gks/win32_window.h private/gks/win32_input.h)
endif()

if(GKS_ENABLE_DIRECT2D)
    target_sources(gks PRIVATE direct2d_workstation.cpp private/gks/direct2d_workstation.h)
    set_property(SOURCE gks.cpp APPEND PROPERTY COMPILE_DEFINITIONS GKS_HAVE_DIRECT2D)
    target_link_libraries(gks PRIVATE d2d1 dwrite windowscodecs ole32 user32 gdi32)
endif()

if(GKS_ENABLE_OPENGL)
    target_sources(gks PRIVATE opengl_workstation.cpp private/gks/opengl_workstation.h)
    target_include_directories(gks PRIVATE "${GKS_OPENGL_HEADERS}")
    target_link_libraries(gks PRIVATE glfw)
endif()

if(GKS_ENABLE_PDF_FLATE)
    set_source_files_properties(pdf_writer.cpp PROPERTIES COMPILE_DEFINITIONS GKS_HAVE_PDF_FLATE)
    target_link_libraries(gks PRIVATE ZLIB::ZLIB)
endif()

if(GKS_ENABLE_HERSHEY_FONTS)
    target_link_libraries(gks PRIVATE hershey-fonts::hersheyfont)
endif()

if(GKS_ENABLE_OUTLINE_FONTS)
    target_link_libraries(gks PRIVATE Freetype::Freetype)
endif()

if(GKS_ENABLE_SVG_PNG)
    target_sources(gks PRIVATE png_picture.cpp private/gks/png_picture.h)
    set_property(SOURCE gks.cpp png_codec.cpp png_workstation.cpp APPEND PROPERTY COMPILE_DEFINITIONS
        GKS_HAVE_SVG_PNG)
    target_link_libraries(gks PRIVATE PNG::PNG GKS::Cairo)
endif()

target_sources(gks PRIVATE cgm.cpp cgm_input.cpp private/gks/cgm.h
        private/gks/cgm_coordinates.h private/gks/cgm_input.h)
target_link_libraries(gks PRIVATE cgm::cgm tinyxml2::tinyxml2 unofficial::libtess2::libtess2)

add_library(gks-error gkserror.cpp)
target_link_libraries(gks-error PUBLIC gks)
target_folder(gks-error "Libraries")

install(TARGETS gks gks-error EXPORT GKSTargets
    ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
    RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}")
install(DIRECTORY include/gks DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
    FILES_MATCHING PATTERN "*.h")
install(FILES "${CMAKE_CURRENT_BINARY_DIR}/generated/gks/config.h"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/gks")
install(FILES include/gks/calcomp_provider.h
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/gks"
    COMPONENT CalcompProviderSDK)
