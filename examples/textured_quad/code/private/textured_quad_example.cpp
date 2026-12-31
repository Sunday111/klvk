#include <edt/math/math.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/texture/procedural_texture_generator.hpp"
#include "klvk/window.hpp"

// Matches the constant block in textured_quad_2d.vert.
struct PushConstants
{
    edt::Vec4f color{1.f, 0.f, 0.f, 1.f};
    edt::Vec2f scale{0.5f, 0.5f};
    edt::Vec2f translation{0.f, 0.f};
};

class TexturedQuadApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();

        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Textured Quad");

        // Generate circle mask texture
        {
            constexpr auto size = edt::Vec2<size_t>{} + 128;
            const auto pixels = klvk::ProceduralTextureGenerator::CircleMask(size, 2);
            texture_ = gpu_.CreateR8(size.Cast<u32>(), std::span{pixels});
        }

        const auto shader_dir = GetShaderDir() / "textured_quad_2d";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "textured_quad_2d.vert.slang",
            .fragment = shader_dir / "textured_quad_2d.frag.slang",
            .textures = 1,
            .constant_bytes = sizeof(PushConstants),
            .blend = klvk::rhi::Blend::Straight,
        });
    }

    void Tick() override
    {
        klvk::Application::Tick();

        const PushConstants push_constants{
            .color = edt::Math::GetRainbowColorsA(GetTimeSeconds()).Cast<float>() / 255.f,
        };
        gpu_.SetPipeline(pipeline_);
        gpu_.SetTexture(0, texture_);
        gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
        gpu_.Draw(6);
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Texture texture_;
    klvk::rhi::Pipeline pipeline_;
};

void Main(int argc, char** argv)
{
    TexturedQuadApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
