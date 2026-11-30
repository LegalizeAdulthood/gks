cmake_minimum_required(VERSION 3.16)
project(cgm LANGUAGES CXX)

# Use the upstream library sources without its test targets.
add_subdirectory(lib)
if(MSVC)
    target_compile_options(cgm PRIVATE /bigobj)
endif()
set_property(TARGET cgm PROPERTY INTERFACE_INCLUDE_DIRECTORIES
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/lib/include>"
    "$<INSTALL_INTERFACE:include>")

install(TARGETS cgm EXPORT cgm-config ARCHIVE DESTINATION lib)
install(DIRECTORY lib/include/ DESTINATION include)
install(EXPORT cgm-config NAMESPACE cgm:: DESTINATION lib/cmake/cgm)
