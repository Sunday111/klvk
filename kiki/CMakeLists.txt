cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/edit.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/tree.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/ui.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/kiki/draw.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/kiki/input.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/kiki/tree.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/kiki/ui.hpp)
add_library(kiki STATIC ${module_source_files})
set_generic_compiler_options(kiki PRIVATE)
target_link_libraries(kiki PUBLIC edt)
target_include_directories(kiki PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(kiki PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
