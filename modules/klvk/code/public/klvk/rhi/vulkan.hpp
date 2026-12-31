#pragma once
#include "klvk/rhi/graphics.hpp"
#include "klvk/vulkan/vulkan.hpp"
namespace klvk::rhi
{
// The caller retains ownership through GPU completion.
void SetVulkanVertexBuffer(Graphics&, uint32_t binding, vk::Buffer handle);
}  // namespace klvk::rhi

namespace klvk
{
class DeviceContext;
class VulkanFrame
{
    friend class Application;
    explicit VulkanFrame(Application& app) : app_(app) {}
    Application& app_;

public:
    [[nodiscard]] DeviceContext& GetDeviceContext();
    [[nodiscard]] vk::Format GetSwapchainFormat() const;
    [[nodiscard]] vk::Format GetDepthFormat() const;

    // Valid between PreTick and PostTick: the command buffer of the frame being recorded
    // (inside an active dynamic rendering pass targeting the presentation image)
    // and the index of the frame-in-flight slot it belongs to.
    [[nodiscard]] vk::CommandBuffer GetCurrentCommandBuffer() const;
};
}  // namespace klvk
