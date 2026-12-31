#pragma once

#include "kiki/draw.hpp"
#include "klvk/vulkan/vulkan_common.hpp"

namespace klvk
{
class KikiRenderer;

enum class TextureChannels
{
    Rgba,
    Red
};

class RegisteredUiTexture
{
public:
    [[nodiscard]] static vk::SamplerCreateInfo DefaultSamplerCreateInfo() noexcept;

    RegisteredUiTexture(
        KikiRenderer& renderer,
        vk::ImageView image_view,
        const vk::SamplerCreateInfo& sampler_info = DefaultSamplerCreateInfo(),
        TextureChannels channels = TextureChannels::Rgba);
    RegisteredUiTexture(const RegisteredUiTexture&) = delete;
    RegisteredUiTexture& operator=(const RegisteredUiTexture&) = delete;
    ~RegisteredUiTexture();

    [[nodiscard]] kiki::TextureId GetId() const noexcept { return id_; }

private:
    KikiRenderer& renderer_;
    kiki::TextureId id_;
};
}  // namespace klvk
