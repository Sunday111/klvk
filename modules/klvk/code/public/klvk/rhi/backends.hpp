#pragma once

#include <klvk_rhi/policy.hpp>

namespace klvk::rhi
{
// Build availability is independent of driver and adapter capabilities.
[[nodiscard]] constexpr bool IsBackendBuilt(Backend backend) noexcept
{
    return (backend == Backend::Vulkan && KLVK_ENABLE_VULKAN) || (backend == Backend::OpenGL && KLVK_ENABLE_OPENGL);
}
}  // namespace klvk::rhi
