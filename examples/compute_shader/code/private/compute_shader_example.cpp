#include <fmt/format.h>

#include <array>
#include <edt/math/math.hpp>
#include <kiki/ui.hpp>
#include <optional>
#include <string>

#include "edt/math/rotator.hpp"
#include "klvk/application.hpp"
#include "klvk/camera/camera_3d.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/mouse_events.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rhi/compute.hpp"
#include "klvk/ui/simple_type_widget.hpp"
#include "klvk/window.hpp"

namespace
{
using namespace edt::lazy_matrix_aliases;  // NOLINT

struct Particle
{
    Vec4f position{};
    Vec4f velocity{};
};

struct SimulationPushConstants
{
    Vec4f body_a{};
    Vec4f body_b{};
    float delta_time = 0.f;
    u32 particle_count = 0;
    std::array<u32, 2> padding{};
};

struct GraphicsPushConstants
{
    Mat4f mvp{};
    Vec4f color{};
    Vec4f body_a{};
    Vec4f body_b{};
};

static_assert(sizeof(GraphicsPushConstants) == 112);

struct Body
{
    Vec3f orbit_center{};
    float orbit_radius = 5.f;
    edt::Rotator initial_rotation{};
    edt::Rotator rotation_per_second{};
    edt::Rotator rotation{};
};

namespace rhi = klvk::rhi;

class ComputeShaderApp : public klvk::Application
{
    static constexpr u32 kParticleCount = 1'000'000;
    static constexpr u32 kWorkgroupSize = 128;

    klvk::rhi::Requirements GetGraphicsRequirements() const override
    {
        klvk::rhi::Requirements requirements;
        requirements[klvk::rhi::Feature::Compute] = true;
        requirements[klvk::rhi::Feature::LargePoints] = true;
        return requirements;
    }

    void Initialize() override
    {
        klvk::Application::Initialize();
        SetClearColor({});
        GetWindow().SetSize(1000, 1000);
        // Same title as the klgl version of this example.
        GetWindow().SetTitle("Painter 2d");
        SetTargetFramerate(60.f);
        listener_ = klvk::events::EventListenerMethodCallbacks<&ComputeShaderApp::OnMouseMove>::CreatePtr(this);
        listener_subscription_ = GetEventManager().AddEventListener(*listener_);

        for (Body& body : bodies_) body.rotation = body.initial_rotation;
        const auto directory = GetShaderDir() / "compute_shader";
        const auto particles = MakeParticles();
        const auto data = std::as_bytes(std::span{particles});
        buffer_ = graphics_.CreateBuffer(rhi::BufferUsage::StorageVertex, data.size());
        buffer_.Write(data);
        simulation_.emplace(graphics_, directory / "particles.comp.slang", buffer_, sizeof(SimulationPushConstants));
        rhi::PipelineDesc points{
            .vertex = directory / "bodies.vert.slang",
            .fragment = directory / "particles.frag.slang",
            .constant_bytes = sizeof(GraphicsPushConstants)};
        points.topology = rhi::Topology::PointList;
        points.blend = rhi::Blend::StraightReplaceAlpha;
        bodies_pipeline_ = graphics_.CreatePipeline(points);
        points.vertex = directory / "particles.vert.slang";
        points.bindings = {{.binding = 0, .stride = sizeof(Particle)}};
        points.attributes = {
            {.location = 0, .binding = 0, .format = rhi::VertexFormat::Float4, .offset = offsetof(Particle, position)},
            {.location = 1, .binding = 0, .format = rhi::VertexFormat::Float4, .offset = offsetof(Particle, velocity)}};
        points.vertex_defines = {rhi::VertexDefine::Load(directory / "particles.shader.json", "COLOR_FUNCTION")};
        color_function_ = points.vertex_defines.front().value;
        particles_desc_ = std::move(points);
        particles_pipeline_ = graphics_.CreatePipeline(particles_desc_);
    }

    static std::vector<Particle> MakeParticles()
    {
        std::vector<Particle> particles(kParticleCount);
        const u32 side = static_cast<u32>(std::round(std::cbrt(static_cast<float>(kParticleCount))));
        const Vec3f delta = Vec3f{} + 2.f / static_cast<float>(side);
        u32 index = 0;
        for (u32 x = 0; x != side && index != kParticleCount; ++x)
        {
            for (u32 y = 0; y != side && index != kParticleCount; ++y)
            {
                for (u32 z = 0; z != side && index != kParticleCount; ++z)
                {
                    const Vec3f position = Vec3<u32>{x, y, z}.Cast<float>() * delta - 1.f;
                    particles[index++].position = Vec4f(position, 1.f);
                }
            }
        }
        return particles;
    }

    std::array<Vec4f, 2> UpdateBodies()
    {
        for (Body& body : bodies_)
        {
            body.rotation += body.rotation_per_second * time_step_;
            body.rotation.yaw = std::fmod(body.rotation.yaw, 360.f);
            body.rotation.pitch = std::fmod(body.rotation.pitch, 360.f);
            body.rotation.roll = std::fmod(body.rotation.roll, 360.f);
        }
        std::array<Vec4f, 2> positions{};
        for (size_t i = 0; i != bodies_.size(); ++i)
        {
            positions[i] = Vec4f(
                edt::Math::TransformPos(bodies_[i].rotation.ToMatrix(), Vec3f{bodies_[i].orbit_radius, 0.f, 0.f}),
                1.f);
        }
        return positions;
    }

    GraphicsPushConstants MakeGraphicsConstants(const std::array<Vec4f, 2>& bodies) const
    {
        // Camera matrices are stored transposed (column-major of the true matrix),
        // so multiplying them in reverse order yields the column-major projection *
        // view product that the shader's mat4 reads directly - same idiom as klgl.
        return GraphicsPushConstants{
            .mvp = camera_.GetViewMatrix().MatMul(camera_.GetProjectionMatrix(GetWindow().GetAspect())),
            .color = {1.f, 1.f, 1.f, particle_alpha_},
            .body_a = bodies[0],
            .body_b = bodies[1]};
    }

    void BeforeSwapchainRender() override
    {
        if (particles_desc_.vertex_defines.front().value != color_function_)
        {
            particles_desc_.vertex_defines.front().value = color_function_;
            particles_pipeline_ = graphics_.CreatePipeline(particles_desc_);
        }
        if (time_steps_per_frame_ == 0) body_positions_ = UpdateBodies();
        for (int step = 0; step != time_steps_per_frame_; ++step)
        {
            body_positions_ = UpdateBodies();
            const SimulationPushConstants simulation{
                .body_a = body_positions_[0],
                .body_b = body_positions_[1],
                .delta_time = time_step_,
                .particle_count = kParticleCount};
            simulation_->Dispatch(
                graphics_,
                {(kParticleCount + kWorkgroupSize - 1) / kWorkgroupSize, 1, 1},
                std::as_bytes(std::span{&simulation, 1}));
        }
    }

    void Tick() override
    {
        klvk::Application::Tick();
        HandleInput();
        auto constants = MakeGraphicsConstants(body_positions_);
        graphics_.SetPipeline(particles_pipeline_);
        graphics_.SetVertexBuffer(0, buffer_);
        graphics_.SetConstants(std::as_bytes(std::span{&constants, 1}));
        graphics_.Draw(kParticleCount);
        constants.color = {1.f, 0.f, 0.f, 1.f};
        graphics_.SetPipeline(bodies_pipeline_);
        graphics_.SetConstants(std::as_bytes(std::span{&constants, 1}));
        graphics_.Draw(2);
        RenderGui();
    }

    void RenderGui()
    {
        auto& ui = GetUi();
        if (ui.BeginWindow("Settings"))
        {
            camera_.Widget(ui);
            ui.Slider("Camera speed", camera_speed_, 0.1f, 20.f).Apply(camera_speed_);
            const std::string framerate = fmt::format("Framerate: {:.1f}", GetFramerate());
            ui.Text(framerate);
            ui.Slider("Time step", time_step_, 0.f, 0.0001f).Apply(time_step_);
            ui.Slider("Time steps per frame", time_steps_per_frame_, 0, 40).Apply(time_steps_per_frame_);
            ui.Slider("Particle alpha", particle_alpha_, 0.0001f, 1.f).Apply(particle_alpha_);

            if (ui.Header("Bodies"))
            {
                auto rotator_widget = [&ui](std::string_view title, edt::Rotator& rotator)
                {
                    if (ui.Header(title))
                    {
                        ui.PushId(title);
                        klvk::SimpleTypeWidget(ui, "yaw", rotator.yaw);
                        klvk::SimpleTypeWidget(ui, "pitch", rotator.pitch);
                        klvk::SimpleTypeWidget(ui, "roll", rotator.roll);
                        ui.PopId();
                    }
                };

                for (size_t index = 0; index < bodies_.size(); ++index)
                {
                    auto& body = bodies_[index];
                    ui.PushId(index);
                    if (ui.Header("Body"))
                    {
                        klvk::SimpleTypeWidget(ui, "Orbit center", body.orbit_center);
                        klvk::SimpleTypeWidget(ui, "Orbit radius", body.orbit_radius);
                        rotator_widget("Initial rotation", body.initial_rotation);
                        rotator_widget("Rotation per second", body.rotation_per_second);
                        rotator_widget("Current rotation", body.rotation);
                    }
                    ui.PopId();
                }
            }

            if (ui.Header("Shader"))
            {
                ui.Slider("COLOR_FUNCTION", color_function_, 0, 2).Apply(color_function_);
            }
        }
        ui.EndWindow();
    }

    void HandleInput()
    {
        if (GetUi().WantsKeyboard()) return;
        int right = 0, forward = 0, up = 0;
        if (GetWindow().IsKeyPressed(klvk::Key::W)) ++forward;
        if (GetWindow().IsKeyPressed(klvk::Key::S)) --forward;
        if (GetWindow().IsKeyPressed(klvk::Key::D)) ++right;
        if (GetWindow().IsKeyPressed(klvk::Key::A)) --right;
        if (GetWindow().IsKeyPressed(klvk::Key::E)) ++up;
        if (GetWindow().IsKeyPressed(klvk::Key::Q)) --up;
        Vec3f delta = camera_.GetForwardAxis() * static_cast<float>(forward) +
                      camera_.GetRightAxis() * static_cast<float>(right) + camera_.GetUpAxis() * static_cast<float>(up);
        if (delta.SquaredLength() > 0.f)
        {
            camera_.SetEye(camera_.GetEye() + delta * camera_speed_ * GetLastFrameDurationSeconds());
        }
    }

    void OnMouseMove(const klvk::events::OnMouseMove& event)
    {
        if (!GetWindow().HasInputFocus() || !GetWindow().IsInInputMode() || GetUi().WantsMouse()) return;
        const Vec2f delta = (event.current - event.previous) * 0.01f;
        const auto rotation = camera_.GetRotation();
        camera_.SetRotation(
            {.yaw = rotation.yaw + delta.x(), .pitch = rotation.pitch + delta.y(), .roll = rotation.roll});
    }

private:
    rhi::Graphics graphics_{*this};
    rhi::Buffer buffer_;
    std::optional<rhi::ComputePipeline> simulation_;
    rhi::PipelineDesc particles_desc_;
    rhi::Pipeline particles_pipeline_;
    rhi::Pipeline bodies_pipeline_;
    int color_function_{};
    std::array<Vec4f, 2> body_positions_{};
    std::unique_ptr<klvk::events::IEventListener> listener_;
    klvk::events::EventSubscription listener_subscription_;
    klvk::Camera3d camera_{Vec3f{0.f, 15.f, 0.f}, {.yaw = -90.f}};
    std::array<Body, 2> bodies_{
        Body{
            .orbit_center{0, 0, 0},
            .orbit_radius = 5.f,
            .initial_rotation = {.pitch = 0.f},
            .rotation_per_second = {.yaw = 500.f, .pitch = 600.f, .roll = 700.f}},
        Body{
            .orbit_center{0, 0, 0},
            .orbit_radius = 5.f,
            .initial_rotation = {.pitch = 180.f},
            .rotation_per_second = {.yaw = 500.f, .pitch = 600.f, .roll = 700.f}},
    };
    int time_steps_per_frame_ = 30;
    float camera_speed_ = 5.f;
    float time_step_ = 0.f;
    float particle_alpha_ = 0.1f;
};

void Main(int argc, char** argv)
{
    ComputeShaderApp app;
    app.RunWithArguments(argc, argv);
}
}  // namespace

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
