#include "klvk/ui/registered_ui_texture.hpp"

#include "klvk/kiki/renderer.hpp"

namespace klvk
{

RegisteredUiTexture::RegisteredUiTexture(
    KikiRenderer& renderer,
    const rhi::Texture& texture,
    UiSampler sampler,
    TextureChannels channels)
    : renderer_(renderer),
      id_(renderer.RegisterTexture(texture, sampler, channels))
{
}

RegisteredUiTexture::~RegisteredUiTexture()
{
    renderer_.UnregisterTexture(id_);
}
}  // namespace klvk
