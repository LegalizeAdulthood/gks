gks_example(usa_map usa_map.cpp "<path" "-DCOUNT_PATTERN=<path" -DCOUNT=171)
target_sources(usa_map PRIVATE usa_points.inc)
target_include_directories(usa_map PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}")
