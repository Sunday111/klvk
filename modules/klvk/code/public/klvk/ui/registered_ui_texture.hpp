#pragma once

#include "kiki/draw.hpp"

namespace klvk
{
class KikiRenderer;
namespace rhi
{
class Texture;
}

enum class TextureChannels
{
    Rgba,
    Red
};

struct UiSampler
{
    enum class Filter
    {
        Nearest,
        Linear
    };
    enum class Address
    {
        Repeat,
        MirroredRepeat,
        ClampToEdge,
        ClampToBorder
    };
    enum class Border
    {
        TransparentBlack,
        OpaqueBlack,
        OpaqueWhite
    };
    Filter magnification = Filter::Linear;
    Filter minification = Filter::Nearest;
    Address horizontal = Address::ClampToEdge;
    Address vertical = Address::ClampToEdge;
    Border border = Border::OpaqueBlack;
};

class RegisteredUiTexture
{
public:
    RegisteredUiTexture(
        KikiRenderer& renderer,
        const rhi::Texture& texture,
        UiSampler sampler = {},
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
