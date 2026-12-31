#include "klvk/ui/registered_ui_texture.hpp"

#include "klvk/kiki/renderer.hpp"

namespace klvk
{

vk::SamplerCreateInfo RegisteredUiTexture::DefaultSamplerCreateInfo() noexcept
{
    return vk::SamplerCreateInfo{}
        .setMagFilter(vk::Filter::eLinear)
        .setMinFilter(vk::Filter::eNearest)
        .setMipmapMode(vk::SamplerMipmapMode::eNearest)
        .setAddressModeU(vk::SamplerAddressMode::eClampToEdge)
        .setAddressModeV(vk::SamplerAddressMode::eClampToEdge)
        .setAddressModeW(vk::SamplerAddressMode::eClampToEdge)
        .setBorderColor(vk::BorderColor::eIntOpaqueBlack);
}

RegisteredUiTexture::RegisteredUiTexture(
    KikiRenderer& renderer,
    vk::ImageView image_view,
    const vk::SamplerCreateInfo& sampler_info,
    TextureChannels channels)
    : renderer_(renderer),
      id_(renderer.RegisterTexture(image_view, sampler_info, channels == TextureChannels::Red))
{
}

RegisteredUiTexture::~RegisteredUiTexture()
{
    renderer_.UnregisterTexture(id_);
}
}  // namespace klvk
