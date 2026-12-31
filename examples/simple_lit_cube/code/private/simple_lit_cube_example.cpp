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
#include "klvk/ui/simple_type_widget.hpp"
#include "klvk/vulkan/descriptor_sets.hpp"
#include "klvk/vulkan/device_context.hpp"
#include "klvk/vulkan/gpu_buffer.hpp"
#include "klvk/vulkan/graphics_pipeline_builder.hpp"
#include "klvk/vulkan/vulkan.hpp"
#include "klvk/vulkan/vulkan_common.hpp"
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
    edt::Vec4f light_color{};
    edt::Vec4f object_color{};
    float ambient = 0.1f;
    float specular = 0.5f;
    edt::Vec2f padding{};
};

struct ModelPushConstants
{
    std::array<edt::Vec4f, 4> columns{};
};

static_assert(sizeof(SceneUniforms) == 144);
static_assert(sizeof(ModelPushConstants) == 64);

class SimpleLitCubeApp : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();
        SetDepthBufferEnabled(true);
        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        GetWindow().SetTitle("Simple lit cubes");

        event_listener_ = klvk::events::EventListenerMethodCallbacks<&SimpleLitCubeApp::OnMouseMove>::CreatePtr(this);
        event_subscription_ = GetEventManager().AddEventListener(*event_listener_);

        klvk::DeviceContext& context = GetDeviceContext();
        const auto mesh = klvk::ProceduralMeshGenerator::GenerateCubeMesh();
        std::vector<Vertex> vertices(mesh.vertices.size());
        for (size_t index = 0; index != vertices.size(); ++index)
        {
            vertices[index] = {.position = mesh.vertices[index], .normal = mesh.normals[index]};
        }
        index_count_ = static_cast<u32>(mesh.indices.size());
        vertex_buffer_ = klvk::GpuBuffer(
            context,
            vk::BufferUsageFlagBits::eVertexBuffer,
            vertices.size() * sizeof(vertices.front()),
            true);
        vertex_buffer_.Write(std::as_bytes(std::span{vertices}));
        index_buffer_ = klvk::GpuBuffer(
            context,
            vk::BufferUsageFlagBits::eIndexBuffer,
            mesh.indices.size() * sizeof(mesh.indices.front()),
            true);
        index_buffer_.Write(std::as_bytes(std::span{mesh.indices}));

        CreateDescriptors(context);
        CreatePipeline(context, mesh.topology);

        for (int x = -10; x != 11; ++x)
        {
            for (int y = -10; y != 11; ++y)
            {
                cubes_.push_back(
                    edt::Transform{
                        .translation = edt::Vec3i{x, y, 0}.Cast<float>(),
                        .scale = {0.3f, 0.3f, 0.3f},
                    }
                        .Matrix());
            }
        }
    }

    void CreateDescriptors(klvk::DeviceContext& context)
    {
        descriptor_sets_ = klvk::DescriptorSets::Builder(context)
                               .Binding(
                                   0,
                                   vk::DescriptorType::eUniformBuffer,
                                   vk::ShaderStageFlagBits::eVertex | vk::ShaderStageFlagBits::eFragment)
                               .Build(kFramesInFlight);
        for (size_t index = 0; index != kFramesInFlight; ++index)
        {
            uniform_buffers_[index] =
                klvk::GpuBuffer(context, vk::BufferUsageFlagBits::eUniformBuffer, sizeof(SceneUniforms), true);
            descriptor_sets_.WriteBuffer(index, 0, uniform_buffers_[index].GetHandle(), sizeof(SceneUniforms));
        }
    }

    void CreatePipeline(klvk::DeviceContext& context, vk::PrimitiveTopology topology)
    {
        const vk::PushConstantRange push_constant_range =
            vk::PushConstantRange{}.setStageFlags(vk::ShaderStageFlagBits::eVertex).setSize(sizeof(ModelPushConstants));
        const auto set_layout = descriptor_sets_.GetLayoutView();
        pipeline_layout_ = klvk::PipelineLayout{context, std::span{&set_layout, 1}, std::span{&push_constant_range, 1}};

        const std::filesystem::path shader_dir = GetShaderDir() / "basic_light_3d";
        pipeline_ = klvk::GraphicsPipelineBuilder(*this)
                        .Layout(pipeline_layout_)
                        .VertexShaderFile(shader_dir / "basic_light_3d.vert.slang")
                        .FragmentShaderFile(shader_dir / "basic_light_3d.frag.slang")
                        .Topology(topology)
                        .CullMode(vk::CullModeFlagBits::eBack, vk::FrontFace::eClockwise)
                        .VertexBinding(0, sizeof(Vertex), vk::VertexInputRate::eVertex)
                        .VertexAttribute(0, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, position))
                        .VertexAttribute(1, 0, vk::Format::eR32G32B32Sfloat, offsetof(Vertex, normal))
                        .DepthTest()
                        .Build();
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
            .light_color = {1.f, 1.f, 1.f, 1.f},
            .object_color = {1.f, 0.f, 0.f, 1.f},
        };
        for (size_t column = 0; column != 4; ++column)
        {
            uniforms.view_projection_columns[column] = view_projection.GetColumn(column);
        }
        const size_t frame_index = GetFrameInFlightIndex();
        uniform_buffers_[frame_index].Write(std::as_bytes(std::span{&uniforms, 1}));

        vk::CommandBuffer command_buffer = GetCurrentCommandBuffer();
        const vk::Buffer vertex_buffer = vertex_buffer_.GetHandle();
        constexpr vk::DeviceSize offset = 0;
        const vk::DescriptorSet descriptor_set = descriptor_sets_.Get(frame_index);
        command_buffer.bindPipeline(vk::PipelineBindPoint::eGraphics, pipeline_.get());
        command_buffer.bindDescriptorSets(
            vk::PipelineBindPoint::eGraphics,
            pipeline_layout_.GetHandle(),
            0,
            std::span{&descriptor_set, 1},
            {});
        command_buffer.bindVertexBuffers(0, std::span{&vertex_buffer, 1}, std::span{&offset, 1});
        command_buffer.bindIndexBuffer(index_buffer_.GetHandle(), 0, vk::IndexType::eUint32);
        for (const edt::Mat4f& model : cubes_)
        {
            ModelPushConstants model_constants;
            for (size_t column = 0; column != 4; ++column)
            {
                model_constants.columns[column] = model.GetColumn(column);
            }
            command_buffer.pushConstants(
                pipeline_layout_.GetHandle(),
                vk::ShaderStageFlagBits::eVertex,
                0,
                sizeof(model_constants),
                &model_constants);
            command_buffer.drawIndexed(index_count_, 1, 0, 0, 0);
        }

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
    klvk::GpuBuffer vertex_buffer_;
    klvk::GpuBuffer index_buffer_;
    std::array<klvk::GpuBuffer, kFramesInFlight> uniform_buffers_;
    klvk::DescriptorSets descriptor_sets_;
    klvk::PipelineLayout pipeline_layout_;
    vk::UniquePipeline pipeline_;
    u32 index_count_ = 0;
    float move_speed_ = 5.f;
    std::vector<edt::Mat4f> cubes_;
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
