#include <edt/math/math.hpp>
#include <kiki/ui.hpp>
#include <random>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

enum class ShapeType : u32  // NOLINT(performance-enum-size)
{
    Quad = 0,
    Circle,
    Triangle
};

struct Object
{
    std::array<edt::Vec4f, 3> transform_columns{};
    edt::Vec4u8 color{};
    ShapeType type = ShapeType::Quad;
};

class GeometryShaderApp : public klvk::Application
{
    static constexpr size_t kMaxObjects = 1000;

    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override
    {
        klvk::rhi::Requirements requirements;
        requirements[klvk::rhi::Feature::Geometry] = true;
        return requirements;
    }

    void Initialize() override
    {
        klvk::Application::Initialize();

        SetClearColor({});
        GetWindow().SetSize(2000, 2000);
        GetWindow().SetTitle("Geometry Shader Quads");

        objects_.resize(kMaxObjects);
        std::mt19937 rnd;  // NOLINT
        std::uniform_int_distribution<u32> type_distribution(0, 2);
        for (auto& object : objects_)
        {
            object.type = static_cast<ShapeType>(type_distribution(rnd));
        }

        for (auto& buffer : object_buffers_)
        {
            buffer = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Vertex, kMaxObjects * sizeof(Object));
        }
        const auto shader_dir = GetShaderDir() / "points_to_quads_2d";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "points_to_quads_2d.vert.slang",
            .fragment = shader_dir / "points_to_quads_2d.frag.slang",
            .bindings = {{.binding = 0, .stride = sizeof(Object)}},
            .attributes =
                {{.location = 0, .binding = 0, .format = klvk::rhi::VertexFormat::Float4, .offset = 0},
                 {.location = 1, .binding = 0, .format = klvk::rhi::VertexFormat::Float4, .offset = 16},
                 {.location = 2, .binding = 0, .format = klvk::rhi::VertexFormat::Float4, .offset = 32},
                 {.location = 3,
                  .binding = 0,
                  .format = klvk::rhi::VertexFormat::RGBA8,
                  .offset = offsetof(Object, color)},
                 {.location = 4,
                  .binding = 0,
                  .format = klvk::rhi::VertexFormat::UInt,
                  .offset = offsetof(Object, type)}},
            .constant_bytes = sizeof(float),
            .blend = klvk::rhi::Blend::Straight,
            .topology = klvk::rhi::Topology::PointList,
            .constant_stage = klvk::rhi::Stage::Fragment,
            .geometry = shader_dir / "points_to_quads_2d.geom.slang",
        });
    }

    void Tick() override
    {
        klvk::Application::Tick();

        auto& ui = GetUi();
        if (ui.BeginWindow("Geometry", {.autosize = true}))
        {
            ui.Slider("Border", figure_border_, 0.001f, 0.3f).Apply(figure_border_);
        }
        ui.EndWindow();

        const float color_width = 0.15f;
        const float spiral_rotation = GetTimeSeconds();
        const float p = color_width + (1.f - color_width) * std::abs(std::sin(GetTimeSeconds()));

        const size_t n = 1 + static_cast<size_t>(999 * std::abs(std::sin(GetTimeSeconds() / 4)));
        for (const size_t i : std::views::iota(size_t{0}, n))
        {
            const auto fi = static_cast<float>(i);
            const float k = n > 1 ? fi / static_cast<float>(n - 1) : 0.f;
            const float rotation_around_origin = edt::Math::DegToRad(15.f - 6 * k) * fi - spiral_rotation;

            auto model = edt::Math::ScaleMatrix(edt::Vec2f{1, 1} * (0.01f + k * 0.02f));
            model = edt::Math::RotationMatrix2d(-GetTimeSeconds() * k * 10.f - rotation_around_origin).MatMul(model);
            model = edt::Math::TranslationMatrix(edt::Vec2f{0.03f, 0} + 0.85f * k).MatMul(model);
            model = edt::Math::RotationMatrix2d(rotation_around_origin).MatMul(model);

            for (size_t column = 0; column != 3; ++column)
            {
                const edt::Vec3f matrix_column = model.GetColumn(column);
                objects_[i].transform_columns[column] = edt::Vec4f{matrix_column, 0.f};
            }
            objects_[i].color =
                edt::Math::GetRainbowColorsA((std::clamp(k, p - color_width, p + color_width) + color_width - p) * 6);
        }

        const size_t frame_index = GetFrameInFlightIndex();
        object_buffers_[frame_index].Write(std::as_bytes(std::span{objects_}.first(n)));

        gpu_.SetPipeline(pipeline_);
        gpu_.SetVertexBuffer(0, object_buffers_[frame_index]);
        gpu_.SetConstants(std::as_bytes(std::span{&figure_border_, 1}));
        gpu_.Draw(static_cast<u32>(n));
    }

private:
    float figure_border_ = 0.05f;
    std::vector<Object> objects_;
    klvk::rhi::Graphics gpu_{*this};
    std::array<klvk::rhi::Buffer, kFramesInFlight> object_buffers_;
    klvk::rhi::Pipeline pipeline_;
};

void Main(int argc, char** argv)
{
    GeometryShaderApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
