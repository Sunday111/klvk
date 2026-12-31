#pragma once

#include "klvk/vulkan/vulkan_common.hpp"

// GLFW only declares glfwCreateWindowSurface when Vulkan types are visible.
#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <vector>

#include "klvk/error_handling.hpp"
#include "klvk/integral_aliases.hpp"
#include "platform/glfw/glfw_state.hpp"

namespace klvk
{
[[nodiscard]] inline std::vector<const char*> GetRequiredVulkanInstanceExtensions(const Window& window)
{
    ErrorHandling::Ensure(
        GlfwState::Handle(window) != nullptr,
        "Offscreen windows do not require Vulkan surface extensions");
    u32 extension_count = 0;
    const char** extensions = glfwGetRequiredInstanceExtensions(&extension_count);
    ErrorHandling::Ensure(extensions != nullptr, "GLFW cannot provide Vulkan instance extensions");
    return {extensions, extensions + extension_count};
}

[[nodiscard]] inline vk::UniqueSurfaceKHR CreateVulkanSurface(const Window& window, vk::Instance instance)
{
    auto* handle = GlfwState::Handle(window);
    ErrorHandling::Ensure(handle != nullptr, "Cannot create a Vulkan surface for an offscreen window");
    VkSurfaceKHR surface = VK_NULL_HANDLE;
    VulkanCheck(
        static_cast<vk::Result>(glfwCreateWindowSurface(static_cast<VkInstance>(instance), handle, nullptr, &surface)));
    return vk::UniqueSurfaceKHR{vk::SurfaceKHR{surface}, {instance}};
}

}  // namespace klvk
