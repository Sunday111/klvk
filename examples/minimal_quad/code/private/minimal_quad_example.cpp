#include <edt/math/math.hpp>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

// Matches the constant block in just_color_2d.vert.
struct PushConstants
{
    std::array<edt::Vec4f, 3> transform_columns{};
    edt::Vec4f color{};
};

class QuadApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();

        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Quad");

        const auto shader_dir = GetShaderDir() / "just_color_2d";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "just_color_2d.vert.slang",
            .fragment = shader_dir / "just_color_2d.frag.slang",
            .constant_bytes = sizeof(PushConstants),
        });
    }

    void Tick() override
    {
        klvk::Application::Tick();

        auto m = edt::Math::ScaleMatrix(edt::Vec2f{} + 0.5f);
        m = edt::Math::RotationMatrix2d(GetTimeSeconds()).MatMul(m);
        m = edt::Math::TranslationMatrix(edt::Vec2f{0.5, 0}).MatMul(m);

        PushConstants push_constants{
            .color = edt::Math::GetRainbowColorsA(GetTimeSeconds()).Cast<float>() / 255.f,
        };
        for (size_t column = 0; column != 3; ++column)
        {
            const edt::Vec3f matrix_column = m.GetColumn(column);
            push_constants.transform_columns[column] = edt::Vec4f{matrix_column, 0.f};
        }

        gpu_.SetPipeline(pipeline_);
        gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
        gpu_.Draw(6);
    }

private:
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Pipeline pipeline_;
};

void Main(int argc, char** argv)
{
    QuadApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
