cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
include(yae_debug_info_compression)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/fixtures.hpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/image_test.cpp)
add_executable(klvk_image_test ${module_source_files})
set_generic_compiler_options(klvk_image_test PRIVATE)
target_link_libraries(klvk_image_test PUBLIC klvk_image)
target_include_directories(klvk_image_test PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(klvk_image_test PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
enable_debug_info_compression_for(klvk_image_test)
