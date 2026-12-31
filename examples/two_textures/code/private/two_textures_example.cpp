#include <edt/math/math.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/texture/procedural_texture_generator.hpp"
#include "klvk/window.hpp"

// Matches the constant block in two_textures_2d.vert.
struct PushConstants
{
    edt::Vec4f color{};
    edt::Vec2f scale{0.5f, 0.5f};
    edt::Vec2f translation{};
};

class TwoTexturesApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();

        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Two textures");

        GenerateTextures();
        PreparePipeline();
    }

    void GenerateTextures()
    {
        // Generate triangle mask texture and mirror it
        constexpr auto texture_size = edt::Vec2<size_t>{} + 128;
        auto pixels = klvk::ProceduralTextureGenerator::TriangleMask(texture_size, 2);
        right_triangle_texture_ = gpu_.CreateR8(texture_size.Cast<u32>(), std::span{pixels});

        klvk::ProceduralTextureGenerator::MirrorX(texture_size, pixels);
        left_triangle_texture_ = gpu_.CreateR8(texture_size.Cast<u32>(), std::span{pixels});

        // Generate circle mask texture
        pixels = klvk::ProceduralTextureGenerator::CircleMask(texture_size, 2);
        circle_texture_ = gpu_.CreateR8(texture_size.Cast<u32>(), std::span{pixels});
    }

    void PreparePipeline()
    {
        const auto shader_dir = GetShaderDir() / "two_textures_2d";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "two_textures_2d.vert.slang",
            .fragment = shader_dir / "two_textures_2d.frag.slang",
            .textures = 2,
            .constant_bytes = sizeof(PushConstants),
            .blend = klvk::rhi::Blend::Straight,
        });
    }

    void Tick() override
    {
        klvk::Application::Tick();

        gpu_.SetPipeline(pipeline_);
        gpu_.SetTexture(0, circle_texture_);
        PushConstants push_constants{
            .color = edt::Math::GetRainbowColorsA(GetTimeSeconds()).Cast<float>() / 255.f,
        };

        auto draw = [&](const klvk::rhi::Texture& triangle, const edt::Vec2f& translation)
        {
            push_constants.translation = translation;
            gpu_.SetTexture(1, triangle);
            gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
            gpu_.Draw(6);
        };

        draw(right_triangle_texture_, {0.5f, 0.f});
        draw(left_triangle_texture_, {-0.5f, 0.f});
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Texture circle_texture_, right_triangle_texture_, left_triangle_texture_;
    klvk::rhi::Pipeline pipeline_;
};

void Main(int argc, char** argv)
{
    TwoTexturesApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
