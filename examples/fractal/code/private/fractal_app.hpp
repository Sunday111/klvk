#pragma once

#include <klvk/events/event_listener_interface.hpp>
#include <klvk/events/event_manager.hpp>
#include <optional>

#include "fractal_diagnostic_config.hpp"
#include "fractal_settings.hpp"
#include "graphics_utils.hpp"
#include "klvk/application.hpp"
#include "klvk/ui/value_combo.hpp"

namespace klvk::events
{
class OnMouseScroll;
}

class SimpleCpuRenderer;
class SimpleGpuRenderer;
class InterpolationWidget;

class FractalApp : public klvk::Application
{
public:
    FractalApp();
    ~FractalApp() noexcept override;

    static constexpr size_t kMaxIterations = 200;

    void Initialize() override;

    void HandleInput();

    void Tick() override;

    void OnMouseScroll(const klvk::events::OnMouseScroll& event);
    [[nodiscard]] std::vector<edt::Vec4u8> CaptureScreenshot() const;

    klvk::rhi::Graphics graphics_{*this};
    FractalPalette palette_{kMaxIterations};
    std::unique_ptr<SimpleGpuRenderer> gpu_;
    std::unique_ptr<SimpleCpuRenderer> cpu_;
    std::unique_ptr<InterpolationWidget> interpolation_widget_;

    std::unique_ptr<klvk::events::IEventListener> event_listener_;
    klvk::events::EventSubscription event_subscription_;
    float zoom_power_ = 0.f;
    float move_speed_ = 0.5f;
    FractalSettings settings_{10};
    bool screenshot = false;
    bool screenshot_with_ui = false;
    bool show_interpolation_widget_ = true;

    std::optional<FractalDiagnosticConfig::ConstantAnimation> constant_animation_;

    void ApplyDiagnosticConfig();
    void UpdateAnimation();

    using Renderer = FractalDiagnosticConfig::Renderer;
    klvk::ValueCombo<Renderer> renderer_combo_{"Renderer"};
};
