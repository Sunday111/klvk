#pragma once

#include <cstdint>

#include "kiki/draw.hpp"

namespace klvk
{
class KikiRenderer;
namespace rhi
{
class Texture;
}

enum class TextureChannels : std::uint8_t
{
    Rgba,
    Red
};

struct UiSampler
{
    enum class Filter : std::uint8_t
    {
        Nearest,
        Linear
    };
    enum class Address : std::uint8_t
    {
        Repeat,
        MirroredRepeat,
        ClampToEdge,
        ClampToBorder
    };
    enum class Border : std::uint8_t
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
    // Use four taps with linear minification to preserve detail down to half size per axis.
    bool wide_minification = false;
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
