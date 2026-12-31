#pragma once

#include <optional>
#include <string>
#include <string_view>
#include <utility>

#include "edt/math/matrix.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/ui/registered_ui_texture.hpp"

namespace kiki
{
class Context;
}

namespace klvk
{
class Application;

class TextureViewer
{
public:
    explicit TextureViewer(
        std::string title,
        vk::SamplerCreateInfo sampler_info = RegisteredUiTexture::DefaultSamplerCreateInfo())
        : title_{std::move(title)},
          sampler_info_{sampler_info}
    {
    }

    void Draw(
        Application& app,
        vk::ImageView image_view,
        edt::Vec2<u32> size,
        std::string_view description = {},
        bool* open = nullptr,
        TextureChannels channels = TextureChannels::Rgba);

private:
    [[nodiscard]] bool DrawSamplerControls(kiki::Context& ui);

    std::string title_;
    vk::SamplerCreateInfo sampler_info_{};
    KikiRenderer* registered_renderer_ = nullptr;
    vk::ImageView registered_view_ = nullptr;
    TextureChannels registered_channels_ = TextureChannels::Rgba;
    std::optional<RegisteredUiTexture> registered_texture_;
    std::string formatted_text_buffer_;
    edt::Vec2f scroll_{};
    float zoom_ = 1.f;
    bool fit_ = true;
    bool panning_ = false;
};
}  // namespace klvk
