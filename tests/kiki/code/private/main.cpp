#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include "kiki/ui.hpp"

void TestTree();
void TestMarkdownFeatures();

namespace
{
using kiki::ButtonId;
using kiki::Context;
using kiki::Key;
using kiki::Vec2f;

void Check(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct FixedFont final : kiki::Font
{
    Vec2f Measure(std::string_view text, float size) override
    {
        return {static_cast<float>(text.size()) * size / 2.f, size};
    }
};

struct Scene
{
    FixedFont font;
    Context ui;

    Scene() { ui.SetFont(font); }

    const kiki::DrawList& Frame(auto&& draw)
    {
        ui.BeginFrame({800, 600}, 1.f / 60.f);
        Check(ui.BeginWindow("Inspector"), "window unexpectedly closed");
        draw();
        ui.EndWindow();
        return ui.EndFrame();
    }
};

void TestRouting()
{
    Scene scene;
    auto& ui = scene.ui;
    ui.Keyboard(Key::Space, true);
    scene.Frame([&] { Check(ui.KeyPressed(Key::Space), "initial press lost"); });
    ui.Keyboard(Key::Space, true);
    scene.Frame([&] { Check(!ui.KeyPressed(Key::Space), "repeat became a fresh key press"); });
    ui.Keyboard(Key::Space, false);
    scene.Frame(
        [&]
        {
            ui.PushId("ab");
            const auto id = ui.Id("c");
            ui.PopId();
            ui.PushId("a");
            Check(ui.Id("bc") != id, "id path boundaries ignored");
            ui.PopId();
            constexpr std::array widths{1.f, 1.f};
            ui.BeginTable(widths);
            auto x = ui.Cursor().x();
            ui.BeginTable(widths);
            auto cell = ui.Item("inner");
            ui.EndTable();
            ui.NextColumn();
            Check(ui.Cursor().x() > x + cell.size.x(), "nested table overwrote outer table state");
            ui.EndTable();
        });
    bool enabled = true;
    std::string text;
    Vec2f point{};
    auto draw = [&]
    {
        point = ui.Cursor() + Vec2f{5, 5};
        ui.BeginDisabled(!enabled);
        ui.InputText("Input", text).Apply(text);
        ui.EndDisabled();
    };
    scene.Frame(draw);
    ui.Move(point);
    ui.Mouse(ButtonId::Left, true);
    scene.Frame(draw);
    ui.Mouse(ButtonId::Left, false);
    ui.Character(U'Q');
    enabled = false;
    scene.Frame(draw);
    Check(text.empty() && !ui.WantsText(), "disabled widget consumed characters");
    constexpr std::array choices{std::pair{std::string_view("Alpha"), 1}, std::pair{std::string_view("Beta"), 2}};
    int selected = 1;
    auto combo = [&]
    {
        point = ui.Cursor() + Vec2f{5, 5};
        ui.Combo<int>("Choose", selected, choices).Apply(selected);
    };
    scene.Frame(combo);
    auto click = [&](float row)
    {
        ui.Move(point + Vec2f{0, row * ui.LineHeight()});
        ui.Mouse(ButtonId::Left, true);
        scene.Frame(combo);
        ui.Mouse(ButtonId::Left, false);
        scene.Frame(combo);
    };
    click(0);
    click(2);
    Check(selected == 2, "combo selection failed");
    const auto& list = scene.Frame(combo);
    Check(std::ranges::none_of(list, [](const auto& d) { return d.text == "Alpha"; }), "combo stayed open");
}

void TestInput()
{
    Scene scene;
    auto& ui = scene.ui;
    ui.SeedCursor({140, 80});
    ui.Keyboard(Key::W, true);
    ui.Wheel({0, 2});
    scene.Frame(
        [&]
        {
            Check(ui.KeyDown(Key::W) && ui.KeyPressed(Key::W), "missing key press");
            Check(
                ui.MousePosition() == Vec2f{140, 80} && ui.MouseDelta() == Vec2f{},
                "cursor seeding generated motion");
            Check(ui.Scroll() == Vec2f{0, 2}, "missing wheel input");
        });
    scene.Frame(
        [&]
        {
            Check(ui.KeyDown(Key::W) && !ui.KeyPressed(Key::W), "held key repeated press");
            Check(ui.Scroll() == Vec2f{}, "wheel delta carried across frames");
        });
    ui.LoseFocus();
    scene.Frame([&] { Check(!ui.KeyDown(Key::W), "lost focus retained key"); });
}

void TestLayout()
{
    Scene scene;
    auto& ui = scene.ui;
    constexpr std::array weights{1.f, 2.f};
    const auto& list = scene.Frame(
        [&]
        {
            Check(ui.Id("Play###state") == ui.Id("Pause###state"), "changing label changed stable id");
            const auto play = ui.Id("Play");
            ui.PushId("nested");
            Check(ui.Id("Play") != play, "nested id collision");
            ui.PopId();
            Check(ui.Id("Play") == play, "id scope leaked");

            ui.BeginTable(weights);
            const auto first = ui.Item("first");
            ui.NextColumn();
            const auto second = ui.Item("second");
            ui.NextColumn();
            const auto next = ui.Item("next");
            ui.EndTable();
            Check(
                std::abs(first.position.y() - second.position.y()) < 0.001f &&
                    second.position.x() >= first.position.x() + first.size.x(),
                "overlapping table cells");
            Check(second.size.x() > first.size.x(), "table ignored column weights");
            Check(
                std::abs(next.position.x() - first.position.x()) < 0.001f && next.position.y() > first.position.y(),
                "table did not wrap");
            ui.Image({31}, {40, 20});
        });
    const auto image = std::ranges::find(list, kiki::TextureId{31}, &kiki::Draw::texture);
    Check(image != list.end() && image->bounds.size == Vec2f{40, 20}, "missing image command");
}

void TestClipping()
{
    Scene scene;
    auto& ui = scene.ui;
    const auto& list = scene.Frame(
        [&]
        {
            ui.BeginChild("Canvas", {80, 40});
            ui.Image({1}, {80, 80});
            ui.Image({2}, {80, 80});
            ui.EndChild();
            ui.Image({3}, {80, 80});
        });
    const auto find = [&](kiki::TextureId id)
    {
        return std::ranges::find(list, id, &kiki::Draw::texture);
    };
    const auto partial = find({1}), outside = find({2}), visible = find({3});
    Check(
        partial != list.end() && partial->bounds.size == Vec2f{80, 80} && partial->clip.size == Vec2f{80, 40},
        "clipping changed image geometry");
    Check(outside == list.end(), "invisible image was submitted");
    Check(visible != list.end() && visible->clip.size == visible->bounds.size, "child clip leaked into parent");
}

void TestCapture()
{
    Scene scene;
    auto& ui = scene.ui;
    Vec2f target{};
    bool enabled = false;
    int clicks = 0;
    auto draw = [&]
    {
        target = ui.Cursor() + Vec2f{8, 8};
        ui.BeginDisabled(!enabled);
        if (ui.Button("Play")) ++clicks;
        ui.EndDisabled();
    };
    scene.Frame(draw);
    auto click = [&]
    {
        ui.Move(target);
        ui.Mouse(ButtonId::Left, true);
        scene.Frame(draw);
        ui.Mouse(ButtonId::Left, false);
        scene.Frame(draw);
    };
    click();
    Check(clicks == 0, "disabled button activated");
    enabled = true;
    click();
    Check(clicks == 1, "click did not activate exactly once");
    ui.OpenModal("Confirm");
    auto modal = [&]
    {
        ui.BeginFrame({800, 600}, 1.f / 60.f);
        if (ui.BeginWindow("Inspector")) draw();
        ui.EndWindow();
        if (ui.BeginModal("Confirm"))
        {
            if (ui.KeyPressed(Key::Escape)) ui.CloseModal();
            ui.EndModal();
        }
        ui.EndFrame();
    };
    modal();
    Check(ui.HasModal(), "modal did not open");
    ui.Mouse(ButtonId::Left, true);
    modal();
    ui.Mouse(ButtonId::Left, false);
    modal();
    Check(clicks == 1 && ui.HasModal(), "modal did not block underlying window");
    ui.Keyboard(Key::Escape, true);
    modal();
    Check(!ui.HasModal(), "modal did not close on cancellation");
}

void TestModalActivation()
{
    Scene scene;
    auto& ui = scene.ui;
    auto frame = [&]
    {
        ui.BeginFrame({800, 600}, 1.f / 60.f);
        if (ui.BeginWindow("Inspector"))
        {
            if (!ui.HasModal()) ui.Focus(ui.Id("Delete"));
            if (ui.Button("Delete")) ui.OpenModal("Confirm");
        }
        ui.EndWindow();
        if (ui.BeginModal("Confirm"))
        {
            if (ui.Button("Cancel")) ui.CloseModal();
            ui.EndModal();
        }
        ui.EndFrame();
    };
    ui.Keyboard(Key::Enter, true);
    frame();
    Check(ui.HasModal(), "opener activated the modal default in the same frame");
    ui.Keyboard(Key::Enter, false);
    frame();
    ui.Keyboard(Key::Enter, true);
    frame();
    Check(!ui.HasModal(), "second Enter did not activate Cancel");
}
void TestFocus()
{
    Scene scene;
    auto& ui = scene.ui;
    int clicks = 0;
    auto draw = [&]
    {
        ui.Button("First");
        ui.BeginDisabled();
        ui.Button("Second");
        ui.EndDisabled();
        if (ui.Button("Third")) ++clicks;
    };
    scene.Frame(
        [&]
        {
            ui.Focus(ui.Id("First"));
            draw();
        });
    ui.Keyboard(Key::Tab, true);
    scene.Frame(
        [&]
        {
            draw();
            Check(ui.Focused(ui.Id("Third")), "tab did not skip disabled control");
        });
    ui.Keyboard(Key::Tab, false);
    ui.Keyboard(Key::Enter, true);
    scene.Frame(draw);
    Check(clicks == 1, "focused button did not handle Enter");
}

void TestSettings()
{
    Scene original;
    original.ui.BeginFrame({800, 600}, 1.f / 60.f);
    constexpr Vec2f position{80, 70}, size{250, 200};
    original.ui.BeginWindow("Inspector", {.position = position, .size = size});
    original.ui.EndWindow();
    original.ui.EndFrame();
    Scene restored;
    restored.ui.LoadSettings(original.ui.SaveSettings());
    restored.Frame(
        [&]
        {
            Check(
                restored.ui.WindowPosition() == position && restored.ui.WindowSize() == size,
                "window settings round trip");
        });
}

void TestDrag(bool commit)
{
    Scene scene;
    auto& ui = scene.ui;
    using Value = std::uint64_t;
    constexpr Value start = std::numeric_limits<Value>::max() - 2;
    Value value = start;
    Vec2f target{};
    kiki::EditResult<Value> result{};
    auto draw = [&]
    {
        target = ui.Cursor() + Vec2f{8, 8};
        result = ui.Drag("Count", value);
        result.Apply(value);
    };
    scene.Frame(draw);
    ui.Move(target);
    ui.Mouse(ButtonId::Left, true);
    scene.Frame(draw);
    Check(result.began && !result.committed && value == start, "drag lost initial precision");
    ui.Move(target + Vec2f{1, 0});
    scene.Frame(draw);
    Check(!result.began && !result.committed && value == start + 1, "drag preview rounded uint64");
    ui.Move({780, 500});
    scene.Frame(draw);
    Check(value == std::numeric_limits<Value>::max() && ui.WantsMouse(), "drag lost capture or overflowed");
    if (commit)
        ui.Mouse(ButtonId::Left, false);
    else
        ui.Keyboard(Key::Escape, true);
    scene.Frame(draw);
    Check(result.committed == commit && result.cancelled != commit, "wrong final edit phase");
    Check(value == (commit ? std::numeric_limits<Value>::max() : start), "incorrect value after drag");
}

void TestText()
{
    Scene scene;
    auto& ui = scene.ui;
    Vec2f target{};
    std::string text;
    auto draw = [&]
    {
        target = ui.Cursor() + Vec2f{8, 8};
        ui.InputText("Name", text).Apply(text);
    };
    scene.Frame(draw);
    ui.Move(target);
    ui.Mouse(ButtonId::Left, true);
    scene.Frame(draw);
    ui.Mouse(ButtonId::Left, false);
    scene.Frame(draw);
    ui.Character(U'é');
    ui.Character(U'中');
    scene.Frame(draw);
    Check(text == "é中", "incorrect Unicode text");
    ui.Keyboard(Key::Backspace, true);
    scene.Frame(draw);
    Check(text == "é", "backspace split a codepoint");
    ui.Keyboard(Key::Backspace, false);
    ui.Keyboard(Key::Escape, true);
    scene.Frame(draw);
    Check(text.empty(), "cancelled edit kept text");
}
}  // namespace

int main()
{
    try
    {
        TestTree();
        TestInput();
        TestMarkdownFeatures();
        TestRouting();
        TestLayout();
        TestClipping();
        TestCapture();
        TestFocus();
        TestModalActivation();
        TestSettings();
        TestDrag(true);
        TestDrag(false);
        TestText();
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
