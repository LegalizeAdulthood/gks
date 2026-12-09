cmake_minimum_required(VERSION 3.15 FATAL_ERROR)
project(CalcompPpdevProvider LANGUAGES CXX)

if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    message(FATAL_ERROR "The CalComp ppdev provider requires a Linux target")
endif()

find_package(Threads REQUIRED)

add_library(calcomp-ppdev MODULE
    calcomp_parallel.cpp
    calcomp_ppdev.cpp
    ../../gks/calcomp_amsterdam.cpp
)
target_compile_features(calcomp-ppdev PRIVATE cxx_std_17)
target_compile_definitions(calcomp-ppdev PRIVATE GKS_CALCOMP_BUILD_PROVIDER)
target_include_directories(calcomp-ppdev PRIVATE . ../../gks/include ../../gks/private)
target_link_libraries(calcomp-ppdev PRIVATE Threads::Threads)
set_target_properties(calcomp-ppdev PROPERTIES CXX_VISIBILITY_PRESET hidden)

install(TARGETS calcomp-ppdev LIBRARY DESTINATION lib)
