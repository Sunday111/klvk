#include <edt/math/math.hpp>
#include <kiki/ui.hpp>

#include "edt/math/transform.hpp"
#include "klvk/application.hpp"
#include "klvk/camera/camera_3d.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/mouse_events.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/mesh/procedural_mesh_generator.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/ui/simple_type_widget.hpp"
#include "klvk/window.hpp"

using namespace edt::lazy_matrix_aliases;  // NOLINT

struct Vertex
{
    edt::Vec3f position{};
    edt::Vec3f normal{};
};

struct SceneUniforms
{
    std::array<edt::Vec4f, 4> view_projection_columns{};
    edt::Vec4f view_position{};
    edt::Vec4f light_position{};
    edt::Vec4f object_color{};
    float ambient = 0.1f;
    float specular = 0.5f;
    edt::Vec2f padding{};
};

struct Model
{
    std::array<edt::Vec4f, 4> columns{};
};

static_assert(sizeof(SceneUniforms) == 128);
static_assert(sizeof(Model) == 64);

class SimpleLitCubeApp : public klvk::Application
{
    klvk::rhi::Requirements GetGraphicsRequirements() const override
    {
        klvk::rhi::Requirements requirements;
        requirements[klvk::rhi::Feature::Depth] = true;
        return requirements;
    }

    void Initialize() override
    {
        klvk::Application::Initialize();
        SetDepthBufferEnabled(true);
        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Simple lit cubes");

        event_listener_ = klvk::events::EventListenerMethodCallbacks<&SimpleLitCubeApp::OnMouseMove>::CreatePtr(this);
        event_subscription_ = GetEventManager().AddEventListener(*event_listener_);

        const auto mesh = klvk::ProceduralMeshGenerator::GenerateCubeMesh();
        std::vector<Vertex> vertices(mesh.vertices.size());
        for (size_t index = 0; index != vertices.size(); ++index)
        {
            vertices[index] = {.position = mesh.vertices[index], .normal = mesh.normals[index]};
        }
        index_count_ = static_cast<u32>(mesh.indices.size());
        vertex_buffer_ = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Vertex, std::span{vertices}.size_bytes());
        vertex_buffer_.Write(std::as_bytes(std::span{vertices}));
        index_buffer_ = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Index, std::span{mesh.indices}.size_bytes());
        index_buffer_.Write(std::as_bytes(std::span{mesh.indices}));

        std::vector<Model> cubes;
        for (int x = -10; x != 11; ++x)
        {
            for (int y = -10; y != 11; ++y)
            {
                const auto matrix =
                    edt::Transform{
                        .translation = edt::Vec3i{x, y, 0}.Cast<float>(),
                        .scale = {0.3f, 0.3f, 0.3f},
                    }
                        .Matrix();
                cubes.push_back({{matrix.GetColumn(0), matrix.GetColumn(1), matrix.GetColumn(2), matrix.GetColumn(3)}});
            }
        }
        instance_count_ = static_cast<u32>(cubes.size());
        instances_ = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Vertex, std::span{cubes}.size_bytes());
        instances_.Write(std::as_bytes(std::span{cubes}));

        const auto shader_dir = GetShaderDir() / "basic_light_3d";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "basic_light_3d.vert.slang",
            .fragment = shader_dir / "basic_light_3d.frag.slang",
            .bindings =
                {{.binding = 0, .stride = sizeof(Vertex)}, {.binding = 1, .stride = sizeof(Model), .instance = true}},
            .attributes =
                {{.location = 0,
                  .binding = 0,
                  .format = klvk::rhi::VertexFormat::Float3,
                  .offset = offsetof(Vertex, position)},
                 {.location = 1,
                  .binding = 0,
                  .format = klvk::rhi::VertexFormat::Float3,
                  .offset = offsetof(Vertex, normal)},
                 {.location = 2, .binding = 1, .format = klvk::rhi::VertexFormat::Float4, .offset = 0},
                 {.location = 3, .binding = 1, .format = klvk::rhi::VertexFormat::Float4, .offset = 16},
                 {.location = 4, .binding = 1, .format = klvk::rhi::VertexFormat::Float4, .offset = 32},
                 {.location = 5, .binding = 1, .format = klvk::rhi::VertexFormat::Float4, .offset = 48}},
            .constant_bytes = sizeof(SceneUniforms),
            .depth = klvk::rhi::Depth::Less,
            .topology = mesh.topology,
            .constant_stage = klvk::rhi::Stage::Both,
            .cull_clockwise = true,
        });
    }

    void Tick() override
    {
        klvk::Application::Tick();
        HandleInput();

        const edt::Mat4f view = camera_.GetViewMatrix().Transposed();
        const edt::Mat4f projection = camera_.GetProjectionMatrix(GetWindow().GetAspect()).Transposed();
        const edt::Mat4f view_projection = projection.MatMul(view);
        SceneUniforms uniforms{
            .view_position = edt::Vec4f{camera_.GetEye(), 1.f},
            .light_position = {9.f, 9.f, 3.f, 1.f},
            .object_color = {1.f, 0.f, 0.f, 1.f},
        };
        for (size_t column = 0; column != 4; ++column)
        {
            uniforms.view_projection_columns[column] = view_projection.GetColumn(column);
        }
        gpu_.SetPipeline(pipeline_);
        gpu_.SetVertexBuffer(0, vertex_buffer_);
        gpu_.SetIndexBuffer(index_buffer_);
        gpu_.SetVertexBuffer(1, instances_);
        gpu_.SetConstants(std::as_bytes(std::span{&uniforms, 1}));
        gpu_.DrawIndexed(index_count_, instance_count_);

        auto& ui = GetUi();
        if (ui.BeginWindow("Settings"))
        {
            camera_.Widget(ui);
            ui.Separator();
            klvk::SimpleTypeWidget(ui, "move_speed", move_speed_);
        }
        ui.EndWindow();
    }

    void OnMouseMove(const klvk::events::OnMouseMove& event)
    {
        constexpr float sensitivity = 0.01f;
        if (GetWindow().HasInputFocus() && GetWindow().IsInInputMode() && !GetUi().WantsMouse())
        {
            const auto delta = (event.current - event.previous) * sensitivity;
            const auto [yaw, pitch, roll] = camera_.GetRotation();
            camera_.SetRotation({.yaw = yaw + delta.x(), .pitch = pitch + delta.y(), .roll = roll});
        }
    }

    void HandleInput()
    {
        if (GetUi().WantsKeyboard()) return;
        int right = 0;
        int forward = 0;
        int up = 0;
        if (GetWindow().IsKeyPressed(klvk::Key::W)) ++forward;
        if (GetWindow().IsKeyPressed(klvk::Key::S)) --forward;
        if (GetWindow().IsKeyPressed(klvk::Key::D)) ++right;
        if (GetWindow().IsKeyPressed(klvk::Key::A)) --right;
        if (GetWindow().IsKeyPressed(klvk::Key::E)) ++up;
        if (GetWindow().IsKeyPressed(klvk::Key::Q)) --up;
        if (std::abs(right) + std::abs(forward) + std::abs(up) == 0) return;

        Vec3f delta = static_cast<float>(forward) * camera_.GetForwardAxis();
        delta += static_cast<float>(right) * camera_.GetRightAxis();
        delta += static_cast<float>(up) * camera_.GetUpAxis();
        camera_.SetEye(camera_.GetEye() + delta * move_speed_ * GetLastFrameDurationSeconds());
    }

private:
    std::unique_ptr<klvk::events::IEventListener> event_listener_;
    klvk::events::EventSubscription event_subscription_;
    klvk::rhi::Graphics gpu_{*this};
    klvk::rhi::Buffer vertex_buffer_, index_buffer_;
    klvk::rhi::Buffer instances_;
    u32 instance_count_ = 0;
    klvk::rhi::Pipeline pipeline_;
    u32 index_count_ = 0;
    float move_speed_ = 5.f;
    klvk::Camera3d camera_{Vec3f{3, 3, 4}, {.yaw = 45, .pitch = 45}};
};

void Main(int argc, char** argv)
{
    SimpleLitCubeApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
