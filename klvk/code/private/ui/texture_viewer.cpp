#include "klvk/ui/texture_viewer.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <iterator>

#include "kiki/ui.hpp"
#include "klvk/application.hpp"

namespace klvk
{
namespace
{
constexpr float kMinimumZoom = 0.01f;
constexpr float kMaximumZoom = 16.f;
constexpr float kWheelZoomStep = 1.2f;

constexpr std::array kFilterChoices{
    std::pair{std::string_view{"Nearest"}, vk::Filter::eNearest},
    std::pair{std::string_view{"Linear"}, vk::Filter::eLinear},
};
constexpr std::array kAddressChoices{
    std::pair{std::string_view{"Repeat"}, vk::SamplerAddressMode::eRepeat},
    std::pair{std::string_view{"Mirrored repeat"}, vk::SamplerAddressMode::eMirroredRepeat},
    std::pair{std::string_view{"Clamp to edge"}, vk::SamplerAddressMode::eClampToEdge},
    std::pair{std::string_view{"Clamp to border"}, vk::SamplerAddressMode::eClampToBorder},
};
constexpr std::array kBorderColorChoices{
    std::pair{std::string_view{"Transparent black (float)"}, vk::BorderColor::eFloatTransparentBlack},
    std::pair{std::string_view{"Transparent black (integer)"}, vk::BorderColor::eIntTransparentBlack},
    std::pair{std::string_view{"Opaque black (float)"}, vk::BorderColor::eFloatOpaqueBlack},
    std::pair{std::string_view{"Opaque black (integer)"}, vk::BorderColor::eIntOpaqueBlack},
    std::pair{std::string_view{"Opaque white (float)"}, vk::BorderColor::eFloatOpaqueWhite},
    std::pair{std::string_view{"Opaque white (integer)"}, vk::BorderColor::eIntOpaqueWhite},
};
}  // namespace

void TextureViewer::Draw(
    Application& app,
    vk::ImageView image_view,
    edt::Vec2<u32> size,
    std::string_view description,
    bool* open,
    TextureChannels channels)
{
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
        registered_view_ != image_view || registered_channels_ != channels)
    {
        registered_texture_.emplace(renderer, image_view, sampler_info_, channels);
        registered_renderer_ = &renderer;
        registered_view_ = image_view;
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
    bool changed = combo("Magnification", sampler_info_.magFilter, kFilterChoices);
    changed |= combo("Minification", sampler_info_.minFilter, kFilterChoices);
    changed |= combo("Horizontal address", sampler_info_.addressModeU, kAddressChoices);
    changed |= combo("Vertical address", sampler_info_.addressModeV, kAddressChoices);
    if (sampler_info_.addressModeU == vk::SamplerAddressMode::eClampToBorder ||
        sampler_info_.addressModeV == vk::SamplerAddressMode::eClampToBorder)
        changed |= combo("Border color", sampler_info_.borderColor, kBorderColorChoices);
    return changed;
}
}  // namespace klvk
