cmake_minimum_required(VERSION 3.29)
include(set_compiler_options)
set(module_source_files
    ${CMAKE_CURRENT_SOURCE_DIR}/code/private/policy.cpp
    ${CMAKE_CURRENT_SOURCE_DIR}/code/public/klvk_rhi/policy.hpp)
add_library(klvk_rhi STATIC ${module_source_files})
set_generic_compiler_options(klvk_rhi PRIVATE)
target_link_libraries(klvk_rhi PRIVATE nlohmann_json)
target_include_directories(klvk_rhi PUBLIC ${CMAKE_CURRENT_SOURCE_DIR}/code/public)
target_include_directories(klvk_rhi PRIVATE ${CMAKE_CURRENT_SOURCE_DIR}/code/private)
