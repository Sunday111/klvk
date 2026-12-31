#include <kiki/ui.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

namespace
{

struct PushConstants
{
    std::array<float, 4> data{};
};

class PostProcessingApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();
        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Post-processing effect");
        const auto shader_dir = GetShaderDir() / "post_processing";
        scene_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "fullscreen.vert.slang",
            .fragment = shader_dir / "scene.frag.slang",
            .constant_bytes = sizeof(PushConstants),
            .constant_stage = klvk::rhi::Stage::Fragment,
            .target = klvk::rhi::Target::RGBA8,
        });
        display_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "fullscreen.vert.slang",
            .fragment = shader_dir / "blur.frag.slang",
            .textures = 1,
            .constant_bytes = sizeof(PushConstants),
            .constant_stage = klvk::rhi::Stage::Fragment,
        });
    }

    void BeforeSwapchainRender() override
    {
        const auto size = GetWindow().GetFramebufferSize();
        if (size != size_)
        {
            gpu_.WaitIdle();
            for (auto& target : targets_) target = gpu_.CreateTarget(size);
            size_ = size;
        }
        const PushConstants push_constants{.data = {GetTimeSeconds(), 0.f, 0.f, 0.f}};

        gpu_.BeginTarget(targets_[GetFrameInFlightIndex()]);
        gpu_.SetPipeline(scene_);
        gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
        gpu_.Draw(6);
        gpu_.EndTarget();
    }

    void Tick() override
    {
        klvk::Application::Tick();
        auto& ui = GetUi();
        if (ui.BeginWindow("Post-processing", {.autosize = true}))
        {
            ui.Slider("Blur radius", radius_, 0, 8).Apply(radius_);
            ui.Slider("Blur spread", spread_, 0.5f, 30.f).Apply(spread_);
            ui.Slider("Blur mix", mix_, 0.f, 1.f).Apply(mix_);
        }
        ui.EndWindow();
        gpu_.SetPipeline(display_);
        gpu_.SetTexture(0, targets_[GetFrameInFlightIndex()]);
        const PushConstants constants{.data = {static_cast<float>(radius_), spread_, mix_, 0.f}};
        gpu_.SetConstants(std::as_bytes(std::span{&constants, 1}));
        gpu_.Draw(6);
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Pipeline scene_, display_;
    std::array<klvk::rhi::Texture, kFramesInFlight> targets_;
    edt::Vec2<u32> size_{};
    int radius_ = 4;
    float spread_ = 12.f;
    float mix_ = 1.f;
};

void Main(int argc, char** argv)
{
    PostProcessingApp app;
    app.RunWithArguments(argc, argv);
}
}  // namespace

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
