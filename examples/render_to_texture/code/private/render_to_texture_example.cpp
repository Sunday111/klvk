#include <edt/math/math.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

struct ColorPushConstants
{
    std::array<edt::Vec4f, 3> transform_columns{};
    edt::Vec4f color{};
};

class RenderToTextureApp : public klvk::Application
{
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
            .target = klvk::rhi::Target::RGBA8,
        });
        display_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "textured_quad.vert.slang",
            .fragment = shader_dir / "textured_quad.frag.slang",
            .textures = 1,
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
