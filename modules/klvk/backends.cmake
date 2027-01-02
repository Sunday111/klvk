option(KLVK_ENABLE_VULKAN "Build the Vulkan backend" ON)
option(KLVK_ENABLE_OPENGL "Build the OpenGL backend" ON)
if(NOT KLVK_ENABLE_VULKAN AND NOT KLVK_ENABLE_OPENGL)
    message(FATAL_ERROR "klvk requires at least one graphics API. Enable KLVK_ENABLE_VULKAN or KLVK_ENABLE_OPENGL.")
endif()

target_compile_definitions(klvk PUBLIC
    KLVK_ENABLE_VULKAN=$<BOOL:${KLVK_ENABLE_VULKAN}>
    KLVK_ENABLE_OPENGL=$<BOOL:${KLVK_ENABLE_OPENGL}>)

# Use the effective configuration, including project options that override cache entries.
file(GENERATE OUTPUT "${CMAKE_BINARY_DIR}/klvk-backends.txt"
    CONTENT "$<$<BOOL:${KLVK_ENABLE_VULKAN}>:vulkan\n>$<$<BOOL:${KLVK_ENABLE_OPENGL}>:opengl\n>")

get_target_property(klvk_sources klvk SOURCES)
if(NOT KLVK_ENABLE_VULKAN)
    list(FILTER klvk_sources EXCLUDE REGEX "/code/(private/graphics|public/klvk)/vulkan/[^/]+$")
    list(FILTER klvk_sources EXCLUDE REGEX "/code/private/graphics/shader/shader(_cache[^/]*|_interface[^/]*|_reflection[^/]*|_stages)?[.]cpp$")
endif()
if(NOT KLVK_ENABLE_OPENGL)
    list(FILTER klvk_sources EXCLUDE REGEX "/code/(private/graphics|public/klvk)/opengl/[^/]+$")
endif()
set_property(TARGET klvk PROPERTY SOURCES "${klvk_sources}")

# GLFW cannot report minimisation on Wayland. Multi-window presentation
# follows compositor frame callbacks on the underlying surface instead.
if(GLFW_BUILD_WAYLAND)
    target_compile_definitions(klvk PRIVATE KLVK_WAYLAND)
    target_link_libraries(klvk PRIVATE wayland-client)
endif()
