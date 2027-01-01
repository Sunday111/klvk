#include <edt/math/math.hpp>
#include <kiki/ui.hpp>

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
#include "klvk/ui/transform_widget.hpp"
#include "klvk/window.hpp"

using namespace edt::lazy_matrix_aliases;  // NOLINT

struct PushConstants
{
    std::array<edt::Vec4f, 4> transform_columns{};
    edt::Vec4f color{};
};

class CubeApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();

        event_listener_ = klvk::events::EventListenerMethodCallbacks<&CubeApp::OnMouseMove>::CreatePtr(this);
        event_subscription_ = GetEventManager().AddEventListener(*event_listener_);

        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Cube");

        const auto mesh = klvk::ProceduralMeshGenerator::GenerateCubeMesh();
        index_count_ = static_cast<u32>(mesh.indices.size());
        vertex_buffer_ = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Vertex, std::span{mesh.vertices}.size_bytes());
        vertex_buffer_.Write(std::as_bytes(std::span{mesh.vertices}));
        index_buffer_ = gpu_.CreateBuffer(klvk::rhi::BufferUsage::Index, std::span{mesh.indices}.size_bytes());
        index_buffer_.Write(std::as_bytes(std::span{mesh.indices}));

        const auto shader_dir = GetShaderDir() / "just_color_3d";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "just_color_3d.vert.slang",
            .fragment = shader_dir / "just_color_3d.frag.slang",
            .bindings = {{.binding = 0, .stride = sizeof(edt::Vec3f)}},
            .attributes = {{.location = 0, .binding = 0, .format = klvk::rhi::VertexFormat::Float3, .offset = 0}},
            .constant_bytes = sizeof(PushConstants),
            .topology = mesh.topology,
            .cull_clockwise = true,
        });
    }

    void Tick() override
    {
        klvk::Application::Tick();
        HandleInput();

        const edt::Mat4f model = cube_transform_.Matrix();
        const edt::Mat4f view = camera_.GetViewMatrix().Transposed();
        const edt::Mat4f projection = camera_.GetProjectionMatrix(GetWindow().GetAspect()).Transposed();
        const edt::Mat4f transform = projection.MatMul(view.MatMul(model));
        PushConstants push_constants{
            .color = edt::Math::GetRainbowColorsA(GetTimeSeconds()).Cast<float>() / 255.f,
        };
        for (size_t column = 0; column != 4; ++column)
        {
            push_constants.transform_columns[column] = transform.GetColumn(column);
        }

        gpu_.SetPipeline(pipeline_);
        gpu_.SetVertexBuffer(0, vertex_buffer_);
        gpu_.SetIndexBuffer(index_buffer_);
        gpu_.SetConstants(std::as_bytes(std::span{&push_constants, 1}));
        gpu_.DrawIndexed(index_count_);

        auto& ui = GetUi();
        if (ui.BeginWindow("Settings"))
        {
            camera_.Widget(ui);
            ui.Separator();
            klvk::SimpleTypeWidget(ui, "move_speed", move_speed_);
            if (ui.Header("cube")) klvk::TransformWidget(ui, cube_transform_);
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
    klvk::rhi::Pipeline pipeline_;
    u32 index_count_ = 0;
    float move_speed_ = 5.f;
    edt::Transform cube_transform_{.translation = {6, 6, 0}};
    klvk::Camera3d camera_{Vec3f{3, 3, 4}, {.yaw = 45, .pitch = 45}};
};

void Main(int argc, char** argv)
{
    CubeApp app;
    app.RunWithArguments(argc, argv);
}

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
