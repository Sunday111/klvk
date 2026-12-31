cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/decoder.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/image_decoder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/jpeg.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/png.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/png_encoder.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/ppm.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/klvk/image/image.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/klvk/image/image_decoder.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/klvk/image/image_encoder.hpp)
add_library(klvk_image STATIC ${module_source_files})
set_generic_compiler_options(klvk_image PRIVATE)
target_link_libraries(klvk_image PUBLIC edt)
target_link_libraries(klvk_image PRIVATE zlibstatic)
target_include_directories(klvk_image PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(klvk_image PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
