#include "fractal_app.hpp"

#include <cmath>
#include <kiki/ui.hpp>
#include <numbers>

#include "clipboard.hpp"
#include "interpolation_widget.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/mouse_events.hpp"
#include "klvk/window.hpp"
#include "renderers/simple_cpu_renderer.hpp"
#include "renderers/simple_gpu_renderer.hpp"

FractalApp::FractalApp() = default;
FractalApp::~FractalApp() noexcept = default;

void FractalApp::ApplyDiagnosticConfig()
{
    const std::optional config = FractalDiagnosticConfig::FromJSON(GetRunApplicationConfig());
    if (!config) return;

    if (config->renderer)
    {
        size_t index = 0;
        if (*config->renderer == FractalDiagnosticConfig::Renderer::Counting) index = 1;
        if (*config->renderer == FractalDiagnosticConfig::Renderer::SimpleCpu) index = 2;
        renderer_combo_.SetSelectedIndex(index);
    }
    if (config->camera)
    {
        if (config->camera->eye) settings_.camera.eye = *config->camera->eye;
        if (config->camera->zoom)
        {
            settings_.camera.zoom = *config->camera->zoom;
            zoom_power_ = std::log(settings_.camera.zoom) / std::log(1.05f);
        }
    }
    if (config->color_mode) settings_.color_mode = *config->color_mode;
    if (config->colors)
    {
        settings_.colors = *config->colors;
        settings_.num_colors = settings_.colors.size();
        settings_.color_positions.assign(settings_.num_colors, 0.f);
        settings_.DistributePositionsUniformly();
    }
    if (config->show_interpolation_widget)
    {
        show_interpolation_widget_ = *config->show_interpolation_widget;
    }
    if (config->view_rotation_radians) settings_.view_rotation_radians = *config->view_rotation_radians;
    constant_animation_ = config->constant_animation;
}

void FractalApp::UpdateAnimation()
{
    if (!constant_animation_) return;

    const float phase =
        2.f * std::numbers::pi_v<float> *
        (GetTimeSeconds() / constant_animation_->period_seconds + constant_animation_->start_phase_turns);
    settings_.fractal_constant =
        constant_animation_->center + constant_animation_->radius * edt::Vec2f{std::cos(phase), std::sin(phase)};
}

void FractalApp::Initialize()
{
    klvk::Application::Initialize();
    event_listener_ = klvk::events::EventListenerMethodCallbacks<&FractalApp::OnMouseScroll>::CreatePtr(this);
    event_subscription_ = GetEventManager().AddEventListener(*event_listener_);

    SetClearColor({});
    GetWindow().SetSize(1000, 1000);
    GetWindow().SetTitle("Fractal");
    SetTargetFramerate(30.f);

    const auto shaders = GetShaderDir() / "fractal_example";
    interpolation_widget_ = std::make_unique<InterpolationWidget>(graphics_, shaders);
    gpu_ = std::make_unique<SimpleGpuRenderer>(graphics_, shaders);
    cpu_ = std::make_unique<SimpleCpuRenderer>(graphics_, shaders);

    settings_.RandomizeColors();
    settings_.DistributePositionsUniformly();

    renderer_combo_.EmplaceItem("Simple GPU", Renderer::SimpleGpu);
    renderer_combo_.EmplaceItem("Counting", Renderer::Counting);
    renderer_combo_.EmplaceItem("Simple CPU", Renderer::SimpleCpu);
    ApplyDiagnosticConfig();
}

void FractalApp::HandleInput()
{
    if (!GetUi().WantsKeyboard())
    {
        int right = 0;
        int up = 0;
        if (GetWindow().IsKeyPressed(klvk::Key::W)) up += 1;
        if (GetWindow().IsKeyPressed(klvk::Key::S)) up -= 1;
        if (GetWindow().IsKeyPressed(klvk::Key::D)) right += 1;
        if (GetWindow().IsKeyPressed(klvk::Key::A)) right -= 1;
        if (std::abs(right) + std::abs(up))
        {
            edt::Vec2f delta{};
            delta += static_cast<float>(right) * edt::Vec2f::AxisX();
            delta += static_cast<float>(up) * edt::Vec2f::AxisY();
            settings_.camera.eye =
                settings_.camera.eye + delta * move_speed_ * GetLastFrameDurationSeconds() / settings_.camera.zoom;
        }
    }
}

std::vector<edt::Vec4u8> FractalApp::CaptureScreenshot() const
{
    // klvk has no framebuffer readback yet, and Clipboard::AddImage is a stub
    // on linux anyway - the button stays for parity with klgl.
    return {};
}

void FractalApp::Tick()
{
    klvk::Application::Tick();
    HandleInput();
    UpdateAnimation();
    const auto size = GetWindow().GetSize();
    if (!size.Min()) return;
    settings_.SetViewport(klvk::Viewport::FromWindowSize(size));
    if (settings_.changed)
    {
        palette_.Update(graphics_, settings_);
        settings_.changed = false;
    }
    graphics_.SetViewport({}, size.Cast<float>());
    switch (renderer_combo_.GetSelectedItem())
    {
    case Renderer::SimpleGpu:
        gpu_->Render(graphics_, settings_, palette_, SimpleGpuRenderer::Iteration::ComplexPower);
        break;
    case Renderer::Counting:
        gpu_->Render(graphics_, settings_, palette_, SimpleGpuRenderer::Iteration::Quadratic);
        break;
    case Renderer::SimpleCpu:
        cpu_->Render(graphics_, settings_, palette_);
        break;
    }

    if (screenshot)
    {
        auto resolution = GetWindow().GetSize();
        auto pixels = CaptureScreenshot();
        Clipboard::AddImage(resolution.Cast<size_t>(), pixels);
        screenshot = false;
    }

    if (show_interpolation_widget_) interpolation_widget_->Render(graphics_, size.Cast<float>(), palette_);

    auto& ui = GetUi();
    if (ui.BeginWindow("Settings"))
    {
        renderer_combo_.Draw(ui);
        screenshot = ui.Button("Screenshot to clipboard");
        ui.Checkbox("With interface", screenshot_with_ui).Apply(screenshot_with_ui);

        settings_.DrawGUI(ui);
    }
    ui.EndWindow();
}

void FractalApp::OnMouseScroll(const klvk::events::OnMouseScroll& event)
{
    if (GetUi().WantsMouse()) return;

    zoom_power_ += event.value.y();
    settings_.camera.zoom = std::max(std::pow(1.05f, zoom_power_), std::numeric_limits<float>::min());
}
