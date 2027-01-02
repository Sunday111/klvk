#include <edt/math/math.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/kiki/renderer.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

struct ColorPushConstants
{
    std::array<edt::Vec4f, 3> transform_columns{};
    edt::Vec4f color{};
};

class RenderToTextureApp : public klvk::Application
{
    [[nodiscard]] bool ShowTargets() const
    {
        const auto* config = GetRunApplicationConfig();
        return config && config->is_object() && config->value("show_targets", false);
    }
    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override
    {
        klvk::rhi::Requirements requirements;
        requirements[klvk::rhi::Feature::Depth] = ShowTargets();
        return requirements;
    }

    void Initialize() override
    {
        klvk::Application::Initialize();
        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Render to texture");
        const auto shader_dir = GetShaderDir() / "render_to_texture";
        scene_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "color.vert.slang",
            .fragment = shader_dir / "color.frag.slang",
            .constant_bytes = sizeof(ColorPushConstants),
            .depth = ShowTargets() ? klvk::rhi::Depth::Less : klvk::rhi::Depth::Disabled,
            .target = ShowTargets() ? klvk::rhi::Target::RGBA8Depth : klvk::rhi::Target::RGBA8,
        });
        display_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "textured_quad.vert.slang",
            .fragment = shader_dir / "textured_quad.frag.slang",
            .textures = 1,
        });
    }

    struct View
    {
        edt::Vec2<u32> size{};
        klvk::rhi::Texture target;
        std::optional<klvk::RegisteredUiTexture> image;
    };
    std::array<View, 2> views_;

    void Show(View& view, edt::Vec2<u32> size, const std::string& name)
    {
        if (!size.x() || !size.y()) return;
        auto& renderer = GetUiRenderer();
        if (view.size != size)
        {
            view.target = gpu_.CreateTarget(size, klvk::rhi::Target::RGBA8Depth);
            gpu_.BeginTarget(view.target);
            gpu_.EndTarget();
            view.image.emplace(renderer, view.target);
            view.size = size;
        }
        auto& ui = GetUi();
        auto extent = size.Cast<float>();
        auto position = ui.Cursor();
        ui.Image(view.image->GetId(), extent);
        if (GetFrameId() == 0 && GetRunApplicationConfig()->contains("target_directory"))
        {
            bool rejected = false;
            try
            {
                renderer.UploadTarget(
                    {{.bounds = {.position = {}, .size = extent}, .clip = {.position = {}, .size = extent}},
                     {.bounds = {.position = {}, .size = extent},
                      .clip = {.position = {}, .size = extent},
                      .texture = view.image->GetId()}},
                    view.target);
            }
            catch (const std::logic_error&)
            {
                rejected = true;
            }
            if (!rejected || renderer.GetDrawCallCount()) throw std::runtime_error("Target feedback accepted");
            klvk::rhi::Graphics other(*this);
            rejected = false;
            try
            {
                gpu_.RenderTarget(
                    view.target,
                    {},
                    true,
                    [&]
                    {
                        renderer.Render();
                        other.SetPipeline(display_);
                    });
            }
            catch (const std::logic_error&)
            {
                rejected = true;
            }
            if (!rejected) throw std::runtime_error("Foreign target draw accepted");
        }
        const auto frame = GetFrameId() + 1;
        gpu_.RenderTarget(
            view.target,
            {0, 0, 0, 1},
            false,
            [&]
            {
                gpu_.SetPipeline(scene_);
                for (u32 i = 0; i < 2; ++i)
                {
                    const bool near = (frame + i) % 2 == 0;
                    const float x = (near ? -.2f : .2f) + (frame % 2 == 0 ? .08f : -.08f);
                    ColorPushConstants constants{
                        .transform_columns =
                            {edt::Vec4f{.55f, 0, 0, 0},
                             edt::Vec4f{0, .5f, 0, 0},
                             edt::Vec4f{x, 0, near ? .3f : .7f, .12f}},
                        .color = near ? edt::Vec4f{0, 1, 0, 1} : edt::Vec4f{1, 0, 0, 1}};
                    gpu_.SetConstants(std::as_bytes(std::span{&constants, 1}));
                    gpu_.Draw(6);
                }
            });
        renderer.UploadTarget(
            {{.bounds = {.position = {2, 1}, .size = extent},
              .clip = {.position = {}, .size = extent},
              .color = {.r = 255, .g = 255, .b = 255},
              .text = name + std::to_string(frame)}},
            view.target);
        gpu_.RenderTarget(view.target, {}, true, [&] { renderer.Render(); });
        if (!GetRunApplicationConfig()->contains("target_directory")) return;
        auto dir = GetExecutableDir() / GetRunApplicationConfig()->at("target_directory").get<std::string>();
        gpu_.CaptureTarget(
            view.target,
            [dir, name, position](klvk::rhi::Graphics::Capture capture)
            {
                auto file = name + "-" + std::to_string(capture.frame) + "-" +
                            std::to_string(static_cast<int>(position.x())) + "-" +
                            std::to_string(static_cast<int>(position.y())) + ".rgba";
                klvk::Filesystem::WriteFile(dir / file, capture.rgba);
            });
    }
    void BeforeSwapchainRender() override
    {
        if (ShowTargets())
        {
            auto& ui = GetUi();
            if (ui.BeginWindow(
                    "Views",
                    {.position = {}, .size = ui.Size(), .fixed = true, .title = false, .save = false}))
            {
                Show(views_[0], {160, 80}, "A");
                if (GetFrameId() != 1) Show(views_[1], {GetFrameId() == 0 ? 128u : 144u, 72}, "B");
                const kiki::Rect label{.position = {16, 200}, .size = {130, 24}};
                ui.Fill(label, {.r = 0, .g = 0, .b = 0});
                ui.DrawText(label, "Window", {.r = 255, .g = 255, .b = 255});
                ui.Fill({.position = {200, 10}, .size = {80, 100}}, {.r = 0, .g = 0, .b = 0});
                const auto number = std::to_string(GetFrameId() + 1);
                ui.DrawText({.position = {210, 30}, .size = {48, 16}}, "A" + number, {.r = 255, .g = 255, .b = 255});
                ui.DrawText({.position = {210, 60}, .size = {48, 16}}, "B" + number, {.r = 255, .g = 255, .b = 255});
            }
            ui.EndWindow();
            return;
        }
        const auto size = GetWindow().GetFramebufferSize();
        if (size != size_)
        {
            gpu_.WaitIdle();
            for (auto& target : targets_) target = gpu_.CreateTarget(size);
            size_ = size;
        }
        edt::Mat3f transform = edt::Math::ScaleMatrix(edt::Vec2f{} + 0.4f);
        transform = edt::Math::RotationMatrix2d(GetTimeSeconds()).MatMul(transform);
        ColorPushConstants push_constants{
            .color = edt::Math::GetRainbowColorsA(GetTimeSeconds()).Cast<float>() / 255.f,
        };
        for (size_t column = 0; column != 3; ++column)
        {
            const edt::Vec3f value = transform.GetColumn(column);
            push_constants.transform_columns[column] = {value, 0.f};
        }

        gpu_.BeginTarget(targets_[GetFrameInFlightIndex()]);
        gpu_.SetPipeline(scene_);
        gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
        gpu_.Draw(6);
        gpu_.EndTarget();
    }

    void Tick() override
    {
        klvk::Application::Tick();

        if (ShowTargets())
        {
            if (!GetRunApplicationConfig()->contains("target_directory")) return;
            try
            {
                gpu_.CaptureTarget(views_.front().target, [](const auto&) {});
            }
            catch (const std::logic_error&)
            {
                return;
            }
            throw std::runtime_error("Capture allowed inside the display pass");
        }
        gpu_.SetPipeline(display_);
        gpu_.SetTexture(0, targets_[GetFrameInFlightIndex()]);
        gpu_.Draw(6);
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Pipeline scene_, display_;
    std::array<klvk::rhi::Texture, kFramesInFlight> targets_;
    edt::Vec2<u32> size_{};
};

void Main(int argc, char** argv)
{
    RenderToTextureApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
