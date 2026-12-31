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
    explicit TextureViewer(std::string title, UiSampler sampler_info = {})
        : title_{std::move(title)},
          sampler_info_{sampler_info}
    {
    }

    void Draw(
        Application& app,
        const rhi::Texture& texture,
        std::string_view description = {},
        bool* open = nullptr,
        TextureChannels channels = TextureChannels::Rgba);

private:
    [[nodiscard]] bool DrawSamplerControls(kiki::Context& ui);

    std::string title_;
    UiSampler sampler_info_{};
    KikiRenderer* registered_renderer_ = nullptr;
    u64 registered_id_ = 0;
    TextureChannels registered_channels_ = TextureChannels::Rgba;
    std::optional<RegisteredUiTexture> registered_texture_;
    std::string formatted_text_buffer_;
    edt::Vec2f scroll_{};
    float zoom_ = 1.f;
    bool fit_ = true;
    bool panning_ = false;
};
}  // namespace klvk
