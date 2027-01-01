#include <array>
#include <cmath>
#include <kiki/ui.hpp>
#include <memory>
#include <numbers>
#include <optional>
#include <string_view>
#include <vector>

#include "klvk/application.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/rendering/instanced_sprite_renderer_2d.hpp"
#include "klvk/texture/procedural_texture_generator.hpp"
#include "klvk/window.hpp"

namespace
{
struct Orbit
{
    float radius;
    float angle;
    float diameter;
    bool visible = true;

    bool operator==(const Orbit& other) const
    {
        return visible == other.visible &&
               std::array{radius, angle, diameter} == std::array{other.radius, other.angle, other.diameter};
    }
};

struct Planet
{
    std::string_view name;
    edt::Vec4u8 color;
    Orbit orbit;
};

constexpr std::array kPlanets{
    Planet{
        .name = "Ember",
        .color = {255, 139, 89, 255},
        .orbit = {.radius = 0.27f, .angle = 120.f, .diameter = 0.08f}},
    Planet{.name = "Tide", .color = {74, 202, 219, 255}, .orbit = {.radius = 0.52f, .angle = 35.f, .diameter = 0.14f}},
    Planet{
        .name = "Iris",
        .color = {182, 149, 254, 255},
        .orbit = {.radius = 0.78f, .angle = 230.f, .diameter = 0.10f}}};

class Gallery : public klvk::Application
{
    struct Change
    {
        size_t index;
        Orbit before;
    };

    void Initialize() override
    {
        klvk::Application::Initialize();
        GetWindow().SetTitle("Kiki | Orbit editor");
        GetWindow().SetSize(1120, 700);
        SetClearColor({0.035f, 0.05f, 0.085f, 1.f});
        constexpr edt::Vec2<u32> size{512, 512};
        sprites_ = std::make_unique<klvk::InstancedSpriteRenderer2d>(
            gpu_,
            size,
            klvk::ProceduralTextureGenerator::CircleMask(size.Cast<size_t>(), 2));

        auto& tree = GetUi().tree;
        auto& inspector = tree.Get(tree.Create<kiki::Window>(
            "Orbit editor",
            kiki::WindowOptions{
                .position = {22, 60},
                .size = edt::Vec2f{310, 260} * GetUi().Scale(),
                .autosize = true}));
        inspector.Add<kiki::Label>("PLANETS");
        auto& row = tree.Get(inspector.Add<kiki::Row>());
        for (size_t i = 0; i < planets_.size(); ++i)
        {
            auto& button = tree.Get(row.Add<kiki::Button>(planets_[i].name));
            button.OnClick([this, i] { next_selection_ = i; });
        }
        name_ = inspector.Add<kiki::Label>("Inspector");
        visible_ = inspector.Add<kiki::Checkbox>("Visible");
        tree.Get(visible_).OnEdit([this](const kiki::EditResult<bool>& edit) { Edit(&Orbit::visible, edit); });
        auto add_slider = [&](std::string_view label, float min, float max, float Orbit::* field)
        {
            auto handle = inspector.Add<kiki::Slider<float>>(label);
            auto& slider = tree.Get(handle);
            slider.SetRange({.min = min, .max = max});
            slider.OnEdit([this, field](const kiki::EditResult<float>& edit) { Edit(field, edit); });
            return handle;
        };
        radius_ = add_slider("Orbit radius", 0.2f, 0.84f, &Orbit::radius);
        angle_ = add_slider("Angle", 0.f, 360.f, &Orbit::angle);
        diameter_ = add_slider("Diameter", 0.03f, 0.24f, &Orbit::diameter);
        auto& actions = tree.Get(inspector.Add<kiki::Row>());
        undo_ = actions.Add<kiki::Button>("Undo");
        tree.Get(undo_).OnClick(
            [this]
            {
                if (history_.empty()) return;
                auto change = history_.back();
                history_.pop_back();
                planets_[change.index].orbit = change.before;
                Select(change.index);
            });
        tree.Get(actions.Add<kiki::Button>("Reset planet"))
            .OnClick(
                [this]
                {
                    const auto& initial = kPlanets[selected_].orbit;
                    auto& current = planets_[selected_].orbit;
                    if (current == initial) return;
                    history_.push_back({.index = selected_, .before = current});
                    current = initial;
                    Select(selected_);
                });
        Select(1);
    }

    void Select(size_t index)
    {
        selected_ = index;
        auto& tree = GetUi().tree;
        const auto& planet = planets_[index];
        committed_ = planet.orbit;
        tree.Get(name_).SetLabel(planet.name);
        tree.Get(radius_).SetValue(planet.orbit.radius);
        tree.Get(angle_).SetValue(planet.orbit.angle);
        tree.Get(diameter_).SetValue(planet.orbit.diameter);
        tree.Get(visible_).SetValue(planet.orbit.visible);
        tree.Get(undo_).SetEnabled(!history_.empty());
    }

    template <typename T>
    void Edit(T Orbit::* field, const kiki::EditResult<T>& edit)
    {
        auto& orbit = planets_[selected_].orbit;
        if (edit.cancelled)
        {
            orbit.*field = committed_.*field;
        }
        else if (edit.changed)
        {
            orbit.*field = edit.value;
        }
        if (edit.committed)
        {
            auto before = committed_;
            committed_.*field = orbit.*field;
            if (before == committed_) return;
            history_.push_back({.index = selected_, .before = before});
            GetUi().tree.Get(undo_).SetEnabled(true);
        }
    }

    void Tick() override
    {
        klvk::Application::Tick();
        if (next_selection_)
        {
            Select(*next_selection_);
            next_selection_.reset();
        }
        const float aspect = GetWindow().GetAspect();
        auto circle = [&](edt::Vec2f position, float radius, edt::Vec4u8 color)
        {
            sprites_->Add({position.x() / aspect + 0.30f, position.y()}, color, {radius / aspect, radius});
        };
        sprites_->Clear();
        constexpr float radians = std::numbers::pi_v<float> / 180.f;
        const auto direction = [](float angle)
        {
            return edt::Vec2f{std::cos(angle * radians), std::sin(angle * radians)};
        };
        for (size_t i = 0; i < planets_.size(); ++i)
        {
            const auto& planet = planets_[i];
            if (!planet.orbit.visible) continue;
            auto tint = planet.color;
            tint.w() = i == selected_ ? 155 : 60;
            for (int angle = 0; angle < 360; angle += 3)
            {
                circle(direction(static_cast<float>(angle)) * planet.orbit.radius, 0.004f, tint);
            }
        }
        circle({}, 0.15f, {255, 170, 50, 24});
        circle({}, 0.12f, {255, 170, 50, 46});
        circle({}, 0.095f, {255, 202, 94, 255});
        for (size_t i = 0; i < planets_.size(); ++i)
        {
            const auto& [name, color, orbit] = planets_[i];
            if (!orbit.visible) continue;
            const auto center = direction(orbit.angle) * orbit.radius;
            const float radius = orbit.diameter * 0.5f;
            if (i == selected_)
            {
                circle(center, radius + 0.018f, {237, 244, 255, 255});
                circle(center, radius + 0.012f, {8, 13, 22, 255});
            }
            circle(center, radius, color);
        }
        sprites_->Render(edt::Mat3f::Identity());
    }

    std::array<Planet, kPlanets.size()> planets_ = kPlanets;
    size_t selected_ = 0;
    std::optional<size_t> next_selection_;
    Orbit committed_{};
    std::vector<Change> history_;
    kiki::Handle<kiki::Label> name_;
    kiki::Handle<kiki::Checkbox> visible_;
    kiki::Handle<kiki::Slider<float>> radius_, angle_, diameter_;
    kiki::Handle<kiki::Button> undo_;
    klvk::rhi::Graphics gpu_{*this};
    std::unique_ptr<klvk::InstancedSpriteRenderer2d> sprites_;
};

void Run(int argc, char** argv)
{
    Gallery app;
    app.RunWithArguments(argc, argv);
}
}  // namespace
int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Run, argc, argv);
}
