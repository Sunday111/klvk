#include <array>
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <kiki/ui.hpp>
#include <new>
#include <string>
#include <string_view>

namespace
{
size_t allocations{};
}

void* operator new(size_t bytes)
{
    if (auto* ptr = std::malloc(bytes == 0 ? 1 : bytes))
    {
        ++allocations;
        return ptr;
    }
    throw std::bad_alloc{};
}
void operator delete(void* ptr) noexcept
{
    std::free(ptr);
}
void operator delete(void* ptr, size_t) noexcept
{
    std::free(ptr);
}

namespace
{
class FixedFont final : public kiki::Font
{
    edt::Vec2f Measure(std::string_view text, float size) override
    {
        return {static_cast<float>(text.size()) * size * 0.6f, size};
    }
};

enum class Work
{
    Idle,
    Interaction,
    Relayout,
    Scroll
};

void Measure(size_t count, Work work, std::string_view name)
{
    FixedFont font;
    kiki::Context ui;
    ui.SetFont(font);
    ui.SeedCursor({60, 60});
    auto& panel = ui.tree.Get(ui.tree.Create<kiki::Window>(
        "Bench",
        kiki::WindowOptions{.position = {0, 0}, .size = {480, 640}, .fixed = true, .title = false, .save = false}));
    if (work == Work::Scroll)
    {
        panel.Add<kiki::VirtualList>(
            "List",
            count,
            edt::Vec2f{450, 575},
            ui.LineHeight(),
            [](kiki::Context& context, size_t) { context.Text("Property"); });
    }
    else
    {
        for (size_t i = 0; i < count; ++i) panel.Add<kiki::Checkbox>("Property " + std::to_string(i));
    }
    auto frame = [&](size_t i)
    {
        switch (work)
        {
        case Work::Idle:
            break;
        case Work::Interaction:
            ui.Move({40, 18.f + ui.LineHeight() * static_cast<float>((i / 2) % 12)});
            ui.Mouse(kiki::ButtonId::Left, i % 2 == 0);
            break;
        case Work::Relayout:
            ui.tree.InvalidateLayout();
            break;
        case Work::Scroll:
            ui.Wheel({0, i % 40 < 20 ? -1.f : 1.f});
            break;
        }
        ui.BeginFrame({800, 640}, 1.f / 60.f);
        return ui.EndFrame().size();
    };
    constexpr size_t warmup = 40;
    constexpr size_t samples = 200;
    for (size_t i = 0; i < warmup; ++i) frame(i);
    size_t measured = 0, painted = 0, draws = 0;
    auto baseline = allocations;
    auto start = std::chrono::steady_clock::now();
    for (size_t i = 0; i < samples; ++i)
    {
        draws += frame(i);
        auto stats = ui.tree.Stats();
        measured += stats.measured;
        painted += stats.painted;
    }
    const auto elapsed = std::chrono::duration<double, std::micro>(std::chrono::steady_clock::now() - start);
    auto average = [](size_t total)
    {
        return static_cast<double>(total) / samples;
    };
    std::printf(
        "%zu,%.*s,%.3f,%.2f,%.2f,%.2f,%.2f\n",
        count,
        static_cast<int>(name.size()),
        name.data(),
        elapsed.count() / samples,
        average(allocations - baseline),
        average(measured),
        average(painted),
        average(draws));
}
}  // namespace
int main()
{
    std::puts("rows,workload,us_per_frame,allocations,measured,painted,draw_commands");
    for (size_t count : {100u, 1000u, 10000u})
    {
        Measure(count, Work::Idle, "idle");
        Measure(count, Work::Interaction, "interaction");
        Measure(count, Work::Relayout, "relayout");
        Measure(count, Work::Scroll, "scroll");
    }
}
