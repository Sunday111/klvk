#include "klvk/ui/texture_viewer.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

#include "kiki/ui.hpp"
#include "klvk/application.hpp"
#include "klvk/rhi/graphics.hpp"

namespace klvk
{
namespace
{
constexpr float kMinimumZoom = 0.01f;
constexpr float kMaximumZoom = 16.f;
constexpr float kWheelZoomStep = 1.2f;

constexpr std::array kFilterChoices{
    std::pair{std::string_view{"Nearest"}, UiSampler::Filter::Nearest},
    std::pair{std::string_view{"Linear"}, UiSampler::Filter::Linear},
};
constexpr std::array kAddressChoices{
    std::pair{std::string_view{"Repeat"}, UiSampler::Address::Repeat},
    std::pair{std::string_view{"Mirrored repeat"}, UiSampler::Address::MirroredRepeat},
    std::pair{std::string_view{"Clamp to edge"}, UiSampler::Address::ClampToEdge},
    std::pair{std::string_view{"Clamp to border"}, UiSampler::Address::ClampToBorder},
};
constexpr std::array kBorderColorChoices{
    std::pair{std::string_view{"Transparent black"}, UiSampler::Border::TransparentBlack},
    std::pair{std::string_view{"Opaque black"}, UiSampler::Border::OpaqueBlack},
    std::pair{std::string_view{"Opaque white"}, UiSampler::Border::OpaqueWhite},
};
}  // namespace

void TextureViewer::Draw(
    Application& app,
    const rhi::Texture& texture,
    std::string_view description,
    bool* open,
    TextureChannels channels)
{
    const auto size = texture.Size();
    auto& ui = app.GetUi();
    if (!ui.MouseDown(kiki::ButtonId::Middle)) panning_ = false;
    const auto viewport = ui.Size();
    const edt::Vec2f extent{std::min(420.f * ui.Scale(), viewport.x()), std::min(460.f * ui.Scale(), viewport.y())};
    if (!ui.BeginWindow(title_, {.position = {viewport.x() - extent.x(), 0.f}, .size = extent}, open))
    {
        panning_ = false;
        ui.EndWindow();
        return;
    }
    formatted_text_buffer_.clear();
    if (!description.empty())
    {
        formatted_text_buffer_.append(description);
        formatted_text_buffer_.append(" | ");
    }
    fmt::format_to(std::back_inserter(formatted_text_buffer_), "{} x {} texture", size.x(), size.y());
    ui.Text(formatted_text_buffer_);

    auto& renderer = app.GetUiRenderer();
    if (DrawSamplerControls(ui) || !registered_texture_ || registered_renderer_ != &renderer ||
        registered_id_ != texture.Id() || registered_channels_ != channels)
    {
        registered_texture_.emplace(renderer, texture, sampler_info_, channels);
        registered_renderer_ = &renderer;
        registered_id_ = texture.Id();
        registered_channels_ = channels;
    }

    ui.Checkbox("Fit", fit_).Apply(fit_);
    ui.SameLine();
    if (ui.Button("1:1"))
    {
        fit_ = false;
        zoom_ = 1.f;
    }
    ui.SameLine();
    if (auto edit = ui.Slider("##Texture zoom", zoom_ * 100.f, kMinimumZoom * 100.f, kMaximumZoom * 100.f, true);
        edit.changed)
    {
        fit_ = false;
        zoom_ = edit.value / 100.f;
    }
    ui.Text("Ctrl+wheel to zoom, middle-drag to pan");
    const auto canvas = ui.Available();
    if (canvas.x() > 0 && canvas.y() > 0 && size.x() && size.y())
    {
        const auto pixels = size.Cast<float>();
        if (fit_)
        {
            zoom_ = std::clamp(std::min(canvas.x() / pixels.x(), canvas.y() / pixels.y()), kMinimumZoom, kMaximumZoom);
            scroll_ = {};
        }
        const auto origin = ui.Cursor();
        const auto display = pixels * zoom_;
        const edt::Vec2f visible{std::min(display.x(), canvas.x()), std::min(display.y(), canvas.y())};
        for (size_t i = 0; i < 2; ++i) scroll_[i] = std::clamp(scroll_[i], 0.f, display[i] - visible[i]);
        ui.Image(registered_texture_->GetId(), visible, scroll_ / display, (scroll_ + visible) / display);
        if (ui.Hovered())
        {
            const float wheel = ui.Scroll().y();
            if (wheel != 0.f && (ui.KeyDown(kiki::Key::LeftCtrl) || ui.KeyDown(kiki::Key::RightCtrl)))
            {
                const auto mouse = ui.MousePosition() - origin;
                const auto anchor = (scroll_ + mouse) / zoom_;
                fit_ = false;
                zoom_ = std::clamp(zoom_ * std::pow(kWheelZoomStep, wheel), kMinimumZoom, kMaximumZoom);
                scroll_ = anchor * zoom_ - mouse;
            }
            else if (wheel != 0.f)
            {
                const bool horizontal = ui.KeyDown(kiki::Key::LeftShift) || ui.KeyDown(kiki::Key::RightShift);
                scroll_[horizontal ? 0 : 1] -= wheel * ui.LineHeight() * 5.f;
            }
            if (ui.MouseClicked(kiki::ButtonId::Middle)) panning_ = true;
        }
        if (panning_) scroll_ -= ui.MouseDelta();
    }
    ui.EndWindow();
}

bool TextureViewer::DrawSamplerControls(kiki::Context& ui)
{
    if (!ui.Header("Sampler")) return false;
    const auto combo = [&ui]<typename T, size_t N>(
                           std::string_view label,
                           T& value,
                           const std::array<std::pair<std::string_view, T>, N>& choices)
    {
        return ui.Combo<T>(label, value, choices).Apply(value);
    };
    bool changed = combo("Magnification", sampler_info_.magnification, kFilterChoices);
    changed |= combo("Minification", sampler_info_.minification, kFilterChoices);
    changed |= combo("Horizontal address", sampler_info_.horizontal, kAddressChoices);
    changed |= combo("Vertical address", sampler_info_.vertical, kAddressChoices);
    if (sampler_info_.horizontal == UiSampler::Address::ClampToBorder ||
        sampler_info_.vertical == UiSampler::Address::ClampToBorder)
    {
        changed |= combo("Border color", sampler_info_.border, kBorderColorChoices);
    }
    return changed;
}
}  // namespace klvk
