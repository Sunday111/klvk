#include <array>
#include <iostream>
#include <klvk/application.hpp>
#include <klvk/error_handling.hpp>
#include <klvk/kiki/renderer.hpp>
#include <klvk/rhi/graphics.hpp>
#include <klvk/timing/timer_manager.hpp>
#include <klvk/window.hpp>

namespace
{
class MultiWindow final : public klvk::Application
{
    struct Panel
    {
        klvk::Window* window{};
        u32 clicks{};
    };
    std::array<Panel, 3> panels_{};
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Texture target_;
    std::optional<klvk::RegisteredUiTexture> image_;
    u64 updates_{}, timers_{};
    bool reopen_{};

    void Open(size_t i) { panels_[i] = {.window = &OpenWindow("Shared view " + std::to_string(i), {450, 320})}; }

    void Initialize() override
    {
        Application::Initialize();
        SetTargetFramerate(60);
        GetWindow().SetTitle("Shared view 0");
        GetWindow().SetSize(450, 320);
        panels_[0].window = &GetWindow();
        Open(1);
        Open(2);
        try
        {
            OpenWindow("Invalid", {0, 320});
            throw std::runtime_error("Invalid window accepted");
        }
        catch (const std::invalid_argument&)
        {
        }
        const auto timer = GetTimerManager().ScheduleEveryFrames(1, [this](const auto&) { ++timers_; });
        (void)timer;
    }

    void BetweenFrames() override
    {
        for (size_t i = 1; i < panels_.size(); ++i)
        {
            auto& panel = panels_[i];
            if (panel.window && panel.window->ShouldClose())
            {
                CloseWindow(*panel.window);
                panel = {};
            }
            if (!panel.window && reopen_) Open(i);
        }
        reopen_ = false;
    }

    void BeforeSwapchainRender() override
    {
        std::array<kiki::Context*, 3> visible{};
        size_t count = 0;
        for (auto& panel : panels_)
        {
            if (!panel.window || !panel.window->Drawable()) continue;
            auto& ui = panel.window->GetUi();
            if (ui.BeginWindow(
                    "Shared target",
                    {.position = {}, .size = ui.Size(), .minimum = {}, .fixed = true, .title = false, .save = false}))
            {
                if (ui.Button("Count")) ++panel.clicks;
                ui.SameLine();
                if (ui.Button("Reopen")) reopen_ = true;
                ui.SameLine();
                ui.Text("Clicks " + std::to_string(panel.clicks));
                visible[count++] = &ui;
            }
            else
            {
                ui.EndWindow();
            }
        }
        if (updates_++ != GetFrameId()) throw std::logic_error("Repeated update");
        if (!count) return;
        if (!image_) target_ = gpu_.CreateTarget({320, 180});
        const float phase = static_cast<float>(updates_ % 180) / 179.f;
        gpu_.RenderTarget(target_, {phase, .25f, 1 - phase, 1}, false, [] {});
        if (!image_) image_.emplace(GetUiRenderer(), target_);
        for (size_t i = 0; i < count; ++i)
        {
            auto& ui = *visible[i];
            ui.Text("Frame " + std::to_string(updates_));
            const auto extent = ui.Available();
            if (extent.Min() > 0) ui.Image(image_->GetId(), extent);
            ui.EndWindow();
        }
    }

    void Tick() override
    {
        if (timers_ != updates_) throw std::logic_error("Timer drift");
        if (updates_ % 30) return;
        std::cout << "Frame " << updates_;
        for (auto panel : panels_)
        {
            if (!panel.window)
            {
                std::cout << " closed";
            }
            else if (!panel.window->Drawable())
            {
                std::cout << " idle";
            }
            else
            {
                std::cout << " " << panel.window->GetUi().Size().x() << "x" << panel.window->GetUi().Size().y() << "@"
                          << panel.window->GetUi().Scale() << "/" << panel.clicks;
            }
        }
        std::cout << std::endl;
    }
};
void Run(int argc, char** argv)
{
    MultiWindow app;
    app.RunWithArguments(argc, argv);
}
}  // namespace
int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Run, argc, argv);
}
