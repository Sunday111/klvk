#pragma once

#include <memory>

#include "kiki/draw.hpp"
#include "klvk/ui/registered_ui_texture.hpp"

namespace klvk
{

class Application;

class KikiRenderer final : public kiki::Font
{
public:
    explicit KikiRenderer(Application& app);
    ~KikiRenderer() override;

    [[nodiscard]] edt::Vec2f Measure(std::string_view text, float pixel_size) override;

    // A frame is prepared outside the rendering pass, then drawn inside its colour-only overlay pass.
    void Upload(const kiki::DrawList& commands);
    void UploadTarget(const kiki::DrawList& commands, const rhi::Texture& destination);
    void Render();

    // Registration retains the texture until all frames using it have completed.
    [[nodiscard]] kiki::TextureId RegisterTexture(
        const rhi::Texture& texture,
        UiSampler sampler = {},
        TextureChannels channels = TextureChannels::Rgba);
    void UnregisterTexture(kiki::TextureId id);

    [[nodiscard]] size_t GetQuadCount() const noexcept;
    [[nodiscard]] size_t GetDrawCallCount() const noexcept;

private:
    friend class NativeWindows;
    void Upload(const kiki::DrawList& commands, edt::Vec2f size);
    void Prepare(const kiki::DrawList&, edt::Vec2f, std::shared_ptr<const void> target);
    struct State;
    std::unique_ptr<State> state_;
};

}  // namespace klvk
