#pragma once

#include <cstdint>
#include <vector>

#include "edt/math/matrix.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/vulkan/render_target.hpp"

VK_DEFINE_HANDLE(VmaAllocation)

namespace klvk
{

class DeviceContext;

class OffscreenRenderTarget final : public RenderTarget
{
public:
    enum class Attachments : std::uint8_t
    {
        ColorOnly,
        ColorDepthStencil
    };
    static constexpr vk::Format kColorFormat = vk::Format::eR8G8B8A8Unorm;

    OffscreenRenderTarget(
        DeviceContext& context,
        edt::Vec2<u32> size,
        size_t image_count,
        vk::ImageUsageFlags additional_color_usage = vk::ImageUsageFlagBits::eTransferSrc,
        vk::Format color_format = kColorFormat,
        Attachments attachments = Attachments::ColorDepthStencil);
    OffscreenRenderTarget(const OffscreenRenderTarget&) = delete;
    OffscreenRenderTarget(OffscreenRenderTarget&&) = delete;
    ~OffscreenRenderTarget() override;

    [[nodiscard]] vk::Format GetFormat() const noexcept override { return color_format_; }
    [[nodiscard]] vk::Format GetDepthStencilFormat() const noexcept override { return depth_stencil_format_; }
    [[nodiscard]] vk::Extent2D GetExtent() const noexcept override { return extent_; }
    [[nodiscard]] size_t GetImageCount() const noexcept override { return color_images_.size(); }
    [[nodiscard]] vk::Image GetImage(size_t index) const override { return color_images_[index]; }
    [[nodiscard]] vk::ImageView GetImageView(size_t index) const override { return color_image_views_[index].get(); }
    [[nodiscard]] vk::Image GetDepthImage(size_t index) const override
    {
        return depth_images_.empty() ? vk::Image{} : depth_images_[index];
    }
    [[nodiscard]] vk::ImageView GetDepthImageView(size_t index) const override
    {
        return depth_image_views_.empty() ? vk::ImageView{} : depth_image_views_[index].get();
    }

private:
    void CreateImages(size_t image_count);
    void DestroyImages();

    DeviceContext* context_ = nullptr;
    vk::Format color_format_;
    vk::Format depth_stencil_format_ = vk::Format::eUndefined;
    vk::ImageUsageFlags additional_color_usage_;
    vk::Extent2D extent_{};
    std::vector<vk::Image> color_images_;
    std::vector<VmaAllocation> color_allocations_;
    std::vector<vk::UniqueImageView> color_image_views_;
    std::vector<vk::Image> depth_images_;
    std::vector<VmaAllocation> depth_allocations_;
    std::vector<vk::UniqueImageView> depth_image_views_;
};

}  // namespace klvk
