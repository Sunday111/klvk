#include <bit>
#include <condition_variable>
#include <edt/math/math.hpp>
#include <edt/threading/thread_name.hpp>
#include <kiki/ui.hpp>
#include <mutex>
#include <random>
#include <string>
#include <thread>

#include "klvk/application.hpp"
#include "klvk/camera/camera_2d.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/events/event_listener_method.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/mouse_events.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk/rendering/curve_renderer_2d.hpp"
#include "klvk/rhi/graphics.hpp"
#include "klvk/window.hpp"

namespace
{
using namespace edt::lazy_matrix_aliases;  // NOLINT

[[nodiscard]] constexpr Vec3f RgbToHsv(Vec3f input)
{
    const float minimum = input.Min();
    const float maximum = input.Max();
    const float delta = maximum - minimum;
    Vec3f output{};
    output[2] = maximum;
    if (delta < 0.00001f) return output;
    if (maximum <= 0.f) return {NAN, 0.f, maximum};
    output[1] = delta / maximum;
    if (input[0] >= maximum)
    {
        output[0] = (input[1] - input[2]) / delta;
    }
    else if (input[1] >= maximum)
    {
        output[0] = 2.f + (input[2] - input[0]) / delta;
    }
    else
    {
        output[0] = 4.f + (input[0] - input[1]) / delta;
    }
    output[0] *= 60.f;
    if (output[0] < 0.f) output[0] += 360.f;
    return output;
}

[[nodiscard]] constexpr Vec3f HsvToRgb(Vec3f input)
{
    if (input[1] <= 0.f) return Vec3f{} + input[2];
    float hue = input[0] >= 360.f ? 0.f : input[0];
    hue /= 60.f;
    const auto sector = static_cast<u8>(hue);
    const float fraction = hue - static_cast<float>(sector);
    const float p = input[2] * (1.f - input[1]);
    const float q = input[2] * (1.f - input[1] * fraction);
    const float t = input[2] * (1.f - input[1] * (1.f - fraction));
    switch (sector)
    {
    case 0:
        return {input[2], t, p};
    case 1:
        return {q, input[2], p};
    case 2:
        return {p, input[2], t};
    case 3:
        return {p, q, input[2]};
    case 4:
        return {t, p, input[2]};
    default:
        return {input[2], p, q};
    }
}

[[nodiscard]] Vec3f LerpHsv(Vec3f a, Vec3f b, float t)
{
    float x = a[0] / 360.f;
    const float y = b[0] / 360.f;
    float delta = std::fmod(y - x + 1.f, 1.f);
    if (delta > 0.5f) delta -= 1.f;
    float hue = std::fmod(x + t * delta, 1.f);
    if (hue < 0.f) hue += 1.f;
    Vec3f result = edt::Math::Lerp(a, b, t);
    result[0] = hue * 360.f;
    return result;
}

class Palette
{
public:
    explicit Palette(size_t size) : colors_(size), positions_(size)
    {
        const float delta = 1.f / static_cast<float>(size - 1);
        for (size_t i = 1; i + 1 < size; ++i) positions_[i] = static_cast<float>(i) * delta;
        positions_.back() = 1.f;
    }

    void Randomize(int seed)
    {
        std::mt19937 random(static_cast<unsigned>(seed));
        std::uniform_real_distribution<float> distribution(0.f, 1.f);
        for (Vec3f& color : colors_) color = color.Transform([&](float) { return distribution(random); });
    }

    [[nodiscard]] std::vector<Vec3f> Compute(size_t size) const
    {
        std::vector<Vec3f> result(size);
        for (size_t i = 0; i != size; ++i)
        {
            const float position = static_cast<float>(i) / static_cast<float>(size - 1);
            size_t left = 0;
            size_t right = colors_.size() - 1;
            for (size_t j = 1; j != colors_.size(); ++j)
            {
                if (positions_[j] > position)
                {
                    left = j - 1;
                    right = j;
                    break;
                }
            }
            const float t = (position - positions_[left]) / (positions_[right] - positions_[left]);
            result[i] = HsvToRgb(LerpHsv(RgbToHsv(colors_[left]), RgbToHsv(colors_[right]), t));
        }
        return result;
    }

private:
    std::vector<Vec3f> colors_;
    std::vector<float> positions_;
};

class CurveFractalApp : public klvk::Application
{
    static constexpr Vec2<u32> kFramebufferResolution{3840, 2160};
    static constexpr size_t kMaxCurves = 10'000;
    static constexpr size_t kMaxCurvesPerFrame = 100;
    static constexpr float kCurveThickness = 1.f;
    static constexpr float kSegmentPixelLength = 8.f;

    using ControlPoint = klvk::CurveRenderer2d::ControlPoint;

    [[nodiscard]] klvk::rhi::Requirements GetGraphicsRequirements() const override
    {
        klvk::rhi::Requirements requirements;
        requirements[klvk::rhi::Feature::FloatAccumulation] = true;
        return requirements;
    }

    void Initialize() override
    {
        klvk::Application::Initialize();
        SetClearColor({});
        GetWindow().SetSize(kFramebufferResolution.x(), kFramebufferResolution.y());
        GetWindow().SetTitle("Curve Fractal");
        listener_ = klvk::events::EventListenerMethodCallbacks<&CurveFractalApp::OnMouseScroll>::CreatePtr(this);
        listener_subscription_ = GetEventManager().AddEventListener(*listener_);

        const auto shader_dir = GetShaderDir() / "curve_fractal";
        pipeline_ = gpu_.CreatePipeline({
            .vertex = shader_dir / "textured_quad.vert.slang",
            .fragment = shader_dir / "textured_quad.frag.slang",
            .textures = 1,
        });
        target_ = gpu_.CreateTarget(kFramebufferResolution, klvk::rhi::Target::RGBA32Float);
        renderer_ = std::make_unique<klvk::CurveRenderer2d>(
            gpu_,
            klvk::CurveRenderer2d::CompositeMode::Accumulate,
            klvk::rhi::Target::RGBA32Float);
        draw_batch_.resize(kMaxCurvesPerFrame);

        const auto initial_viewport = klvk::Viewport::FromWindowSize(GetWindow().GetSize());
        transforms_.Update(camera_, initial_viewport, klvk::AspectRatioPolicy::ShrinkToFit);

        constexpr Vec2f eye{};
        constexpr float sample_extent = 3.f;
        constexpr edt::FloatRange2Df world_range =
            edt::FloatRange2Df::FromMinMax(eye - sample_extent, eye + sample_extent);
        const Vec2f thread_tile = world_range.Extent() / 2.f;
        for (size_t x = 0; x != 4; ++x)
        {
            for (size_t y = 0; y != 4; ++y)
            {
                const Vec2f tile_min = Vec2<size_t>{x, y}.Cast<float>() * thread_tile + world_range.Min();
                const auto range = edt::FloatRange2Df::FromMinMax(tile_min, tile_min + thread_tile);
                const size_t producer_index = producers_.size();
                producers_.emplace_back([this, range, producer_index](const std::stop_token& stop)
                                        { ProducerThread(stop, range, producer_index); });
            }
        }
    }

    void ProducerThread(const std::stop_token& stop, const edt::FloatRange2Df world_range, size_t producer_index)
    {
        edt::SetCurrentThreadName("klvk_curve_" + std::to_string(producer_index));
        constexpr size_t max_iterations = 2000;
        const int color_seed = std::bit_cast<int>(std::random_device()());
        Palette palette_settings{10};
        palette_settings.Randomize(color_seed);
        const std::vector<Vec3f> palette = palette_settings.Compute(max_iterations + 1);
        std::mt19937_64 random(static_cast<unsigned>(color_seed));
        std::uniform_real_distribution<float> x_distribution(world_range.Min().x(), world_range.Max().x());
        std::uniform_real_distribution<float> y_distribution(world_range.Min().y(), world_range.Max().y());
        std::vector<ControlPoint> points;

        while (!stop.stop_requested())
        {
            Vec2f z{x_distribution(random), y_distribution(random)};
            points.clear();
            points.push_back({.position = z});
            size_t iteration = 0;
            while (iteration != max_iterations)
            {
                const Vec2f next = edt::Math::ComplexPower(z, Vec2f{6.f, 0.f}) + Vec2f{0.529f, 0.508f};
                points.push_back({.position = {z.y(), -z.x()}});
                if (next.SquaredLength() > world_range.Extent().SquaredLength()) break;
                z = next;
                ++iteration;
            }

            const size_t num_points = points.size();
            if (num_points <= 2) continue;
            for (size_t i = 0; i != num_points; ++i)
            {
                points[i].color = Vec4f(palette[i], 1.f);
                points[i].color.w() = static_cast<float>(i) / static_cast<float>(num_points) * 0.2f;
            }

            std::unique_lock lock(queue_mutex_);
            queue_not_full_.wait(lock, stop, [&] { return produced_curves_.size() < kMaxCurves; });
            if (stop.stop_requested()) break;
            produced_curves_.push_back(std::move(points));
        }
    }

    size_t DrainProducedCurves()
    {
        std::scoped_lock lock(queue_mutex_);
        const size_t count = std::min(kMaxCurvesPerFrame, produced_curves_.size());
        for (size_t i = 0; i != count; ++i)
        {
            draw_batch_[i] = std::move(produced_curves_.back());
            produced_curves_.pop_back();
        }
        if (count != 0) queue_not_full_.notify_all();
        return count;
    }

    void BeforeSwapchainRender() override
    {
        // The offscreen pass renders at kFramebufferResolution, so the curve
        // renderer's viewport_size (which its coverage math keys pixel-space
        // distance on) and the camera aspect must both use that target size, not
        // the window size — they differ whenever the window is smaller than the
        // fixed offscreen target (e.g. a diagnostic capture forces a small size).
        const auto viewport = klvk::Viewport::FromWindowSize(kFramebufferResolution);
        transforms_.Update(camera_, viewport, klvk::AspectRatioPolicy::ShrinkToFit);
        // thickness and segment length are authored in display pixels; scale them
        // to the offscreen target so a curve keeps the same on-screen weight (and
        // the same accumulated density) as when it was drawn at the window size.
        const float target_scale =
            static_cast<float>(kFramebufferResolution.y()) / static_cast<float>(GetWindow().GetSize().y());
        const size_t curve_count = DrainProducedCurves();
        gpu_.BeginTarget(target_, {}, initialized_);
        renderer_->DrawBatch(
            std::span{draw_batch_}.first(curve_count),
            viewport.size.Cast<float>(),
            transforms_.world_to_view,
            kCurveThickness * target_scale,
            kSegmentPixelLength * target_scale);
        gpu_.EndTarget();
        initialized_ = true;
    }

    void Tick() override
    {
        klvk::Application::Tick();
        gpu_.SetPipeline(pipeline_);
        gpu_.SetTexture(0, target_);
        gpu_.Draw(6);
        HandleInput();
    }

    void HandleInput()
    {
        if (GetUi().WantsKeyboard()) return;
        int right = 0;
        int up = 0;
        if (GetWindow().IsKeyPressed(klvk::Key::W)) ++up;
        if (GetWindow().IsKeyPressed(klvk::Key::S)) --up;
        if (GetWindow().IsKeyPressed(klvk::Key::D)) ++right;
        if (GetWindow().IsKeyPressed(klvk::Key::A)) --right;
        if (std::abs(right) + std::abs(up) == 0) return;
        Vec2f delta{};
        delta += static_cast<float>(right) * Vec2f::AxisX();
        delta += static_cast<float>(up) * Vec2f::AxisY();
        camera_.eye = camera_.eye + delta * move_speed_ * GetLastFrameDurationSeconds() / camera_.zoom;
    }

    void OnMouseScroll(const klvk::events::OnMouseScroll& event)
    {
        if (GetUi().WantsMouse()) return;
        zoom_power_ += event.value.y();
        camera_.zoom = std::max(std::pow(1.1f, zoom_power_), 0.1f);
    }

public:
    ~CurveFractalApp() override
    {
        for (std::jthread& producer : producers_) producer.request_stop();
        queue_not_full_.notify_all();
        producers_.clear();
    }

private:
    std::unique_ptr<klvk::events::IEventListener> listener_;
    klvk::events::EventSubscription listener_subscription_;
    klvk::Camera2d camera_{};
    klvk::RenderTransforms2d transforms_{};
    float move_speed_ = 0.5f;
    float zoom_power_ = 0.f;
    std::vector<std::jthread> producers_;
    std::mutex queue_mutex_;
    std::condition_variable_any queue_not_full_;
    std::vector<std::vector<ControlPoint>> produced_curves_;
    std::vector<std::vector<ControlPoint>> draw_batch_;
    klvk::rhi::Graphics gpu_{*this};
    std::unique_ptr<klvk::CurveRenderer2d> renderer_;
    klvk::rhi::Texture target_;
    klvk::rhi::Pipeline pipeline_;
    bool initialized_ = false;
};

void Main(int argc, char** argv)
{
    CurveFractalApp app;
    app.RunWithArguments(argc, argv);
}
}  // namespace

int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Main, argc, argv);
}
