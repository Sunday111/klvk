#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include "kiki/dock_space.hpp"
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

void TestKeyboardEvents()
{
    Context ui;
    ui.Keyboard(Key::LeftCtrl, true);
    ui.Keyboard(Key::S, true);
    ui.Keyboard(Key::S, true);
    ui.Keyboard(Key::S, false);
    ui.Keyboard(Key::LeftCtrl, false);
    ui.Keyboard(Key::RightShift, true);
    ui.Character(U':');
    ui.Keyboard(Key::RightShift, false);
    ui.Character(U'é');
    ui.Keyboard(Key::Backspace, true);
    ui.Character(U'a');
    ui.Keyboard(Key::LeftAlt, true);
    ui.Keyboard(Key::RightSuper, true);
    ui.BeginFrame({640, 480}, .01f);
    const auto events = ui.KeyboardEvents();
    Check(
        events.size() == 9 && events[8].alt && events[8].super && events[1].key == Key::S && events[1].ctrl &&
            !ui.KeyDown(Key::LeftCtrl),
        "Lost shortcut modifiers");
    Check(
        events[3].shift && ui.Characters().substr(events[3].offset, events[3].length) == ":" && !events[4].shift &&
            events[4].key == Key::Count && ui.Characters().substr(events[4].offset, events[4].length) == "é" &&
            events[5].key == Key::Backspace && events[6].offset == 3,
        "Unordered keyboard input");
    ui.EndFrame();
    ui.Focus(42);
    Check(ui.FocusedId() == 42, "Missing focus");
    ui.Character(U'x');
    ui.LoseFocus();
    ui.BeginFrame({640, 480}, .01f);
    Check(ui.KeyboardEvents().empty() && ui.Characters().empty() && !ui.FocusedId(), "Stale keyboard input");
    ui.EndFrame();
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

void TestRelease()
{
    Scene scene;
    auto& ui = scene.ui;
    auto frame = [&]
    {
        ui.BeginFrame({800, 600}, 1.f / 60);
        ui.BeginWindow("Base", {.position = {-15, 0}, .size = {600, 400}, .fixed = true, .title = false});
        bool clicked = ui.Interact(ui.Id("button"), {.position = {50, 50}, .size = {300, 100}});
        ui.EndWindow();
        ui.BeginWindow("Cover", {.position = {200, 20}, .size = {200, 200}});
        ui.EndWindow();
        ui.EndFrame();
        return clicked;
    };
    frame();
    for (bool covered : {false, true})
    {
        ui.Move({100, 100});
        ui.Mouse(ButtonId::Left, true);
        frame();
        ui.Move(covered ? Vec2f{250, 100} : Vec2f{100, 100});
        ui.Mouse(ButtonId::Left, false);
        ui.Move(covered ? Vec2f{100, 100} : Vec2f{250, 100});
        Check(frame() != covered, "later movement changed release ownership");
    }
}

void TestCenter()
{
    Scene scene;
    auto& ui = scene.ui;
    kiki::DockSpace space("world");
    space.Register("Log", kiki::Dock::Bottom);
    space.Register("View", kiki::Dock::Center);
    Check(space.LoadLayout("layout1 .2 .24 .24\n\"Log\" Bottom 1 1 1 80 80"), "pre-centre layout");
    kiki::ImageRegion image;
    kiki::Rect unused;
    bool fit = false;
    auto frame = [&](bool cover = false)
    {
        ui.BeginFrame({800, 600}, 1.f / 60);
        image = {};
        unused = space.Draw(
            ui,
            {.size = ui.Size()},
            [&](std::string_view name)
            {
                if (name == "View") image = ui.Image({34}, fit ? ui.Available() : Vec2f{200, 600});
            });
        if (cover)
        {
            ui.BeginWindow("Cover", {.position = image.bounds.position, .size = {120, 130}});
            ui.EndWindow();
        }
        return ui.EndFrame();
    };
    auto draws = frame();
    Check(unused.size == Vec2f{} && image.clip.size.y() < image.bounds.size.y(), "centre image clip");
    Check(
        !ui.ImageContains(image, image.clip.position + Vec2f{20, image.clip.size.y() + 1}),
        "clipped image took input");
    auto drag = [&](Vec2f point)
    {
        const auto tab = std::ranges::find(draws.rbegin(), draws.rend(), "View", &kiki::Draw::text);
        Check(tab != draws.rend(), "missing tab");
        ui.Move(tab->bounds.position + Vec2f{2, 2});
        ui.Mouse(ButtonId::Left, true);
        ui.Move(point);
        ui.Mouse(ButtonId::Left, false);
        ui.Move({5, 5});
        frame();
        draws = frame();
    };
    fit = true;
    drag({300, 140});
    Check(space.SaveLayout().contains("\"View\" Float") && unused.size.x() >= 800, "centre tab did not float");
    const auto point = image.clip.position + Vec2f{40, 90};
    const auto initial = image.bounds.position;
    ui.Move(point);
    frame();
    ui.Wheel({0, -1});
    frame();
    Check(image.bounds.position == initial, "fit image scrolled on wheel");
    const auto grip = image.clip.position + image.clip.size - Vec2f{3, 3};
    ui.Move(grip);
    ui.Mouse(ButtonId::Left, true);
    frame();
    Check(ui.IsActive() && !ui.ImageContains(image, grip), "resize grip passed click to image");
    const auto old_size = image.bounds.size;
    ui.Mouse(ButtonId::Left, false);
    ui.Move({5, 5});
    frame();
    Check(image.bounds.size == old_size, "post-release movement resized floating window");
    ui.Move(grip);
    ui.Mouse(ButtonId::Left, true);
    ui.Move(grip - Vec2f{20, 20});
    ui.Mouse(ButtonId::Left, false);
    ui.Move({5, 5});
    frame();
    Check(image.bounds.size == old_size - Vec2f{20, 20}, "lost resize between frames");
    ui.Move(grip - Vec2f{20, 20});
    ui.Mouse(ButtonId::Left, true);
    ui.Move(grip);
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(image.bounds.size == old_size && !ui.ImagePressed(image), "resize leaked through to image");
    ui.Move(point);
    ui.Mouse(ButtonId::Right, true);
    ui.Move({5, 5});
    frame();
    Check(ui.ImagePressed(image, ButtonId::Right), "floating image missed press");
    ui.Mouse(ButtonId::Right, false);
    ui.Move({25, 25});
    frame(true);
    Check(ui.MouseReleasePosition(ButtonId::Right) == Vec2f{5, 5}, "lost release before subsequent motion");
    Check(!ui.ImageContains(image, point), "covered image took input");
    ui.OpenModal("Blocked");
    ui.Move(point + Vec2f{140, 0});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    ui.CloseModal();
    frame(true);
    Check(!ui.ImageContains(image, point), "blocked press raised a floating image");
    ui.Move(point);
    ui.Mouse(ButtonId::Right, true);
    draws = frame();
    Check(!ui.ImagePressed(image, ButtonId::Right), "covered press reached newly exposed image");
    ui.Mouse(ButtonId::Right, false);
    frame();
    draws = frame();
    Check(!ui.MouseReleasePosition(ButtonId::Right), "stale release position");
    Check(ui.ImageContains(image, point), "exposed image rejected input");
    drag({400, 15});
    Check(space.SaveLayout().contains("\"View\" Center 1") && unused.size == Vec2f{}, "redock at centre");
    const auto docked = space.SaveLayout();
    ui.Move({15, 15});
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.OpenModal("Modal");
    ui.Move({300, 140});
    ui.Mouse(ButtonId::Left, false);
    ui.CloseModal();
    frame();
    Check(space.SaveLayout() == docked, "cancelled drag docked after modal dismissal");
    ui.OpenModal("Modal");
    ui.Move({15, 15});
    ui.Mouse(ButtonId::Left, true);
    ui.Move({300, 140});
    ui.Mouse(ButtonId::Left, false);
    ui.CloseModal();
    frame();
    Check(space.SaveLayout() == docked, "modal leaked a tab drag");
    ui.OpenModal("Modal");
    ui.Move({100, 130});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    ui.CloseModal();
    frame();
    Check(!ui.ImagePressed(image), "closing a modal leaked a click");
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(ui.ImagePressed(image), "visible image missed a click");
    ui.Move({300, 140});
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.Mouse(ButtonId::Left, false);
    ui.Move({15, 15});
    ui.Mouse(ButtonId::Left, true);
    frame();
    (void)space.TakeLayoutChange();
    Check(space.SaveLayout() == docked && ui.IsActive(), "preceding release dropped a newly pressed tab");
    ui.Move({300, 140});
    ui.Mouse(ButtonId::Left, false);
    ui.Move({200, 160});
    ui.Mouse(ButtonId::Left, true);
    frame();
    Check(space.SaveLayout().contains("\"View\" Float"), "new press lost previous tab drop");
    Check(space.TakeLayoutChange(), "new press delayed previous drop notification");
    ui.LoseFocus();
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(!ui.MouseReleasePosition(ButtonId::Left), "focus loss left a stale release");
    space.Reset();
    Check(space.LoadLayout(docked) && space.SaveLayout() == docked, "centre layout round trip");
    kiki::DockSpace old("legacy");
    old.Register("Log", kiki::Dock::Bottom);
    Check(old.LoadLayout(docked), "legacy reader");
    ui.BeginFrame({800, 600}, 1.f / 60);
    const auto free = old.Draw(ui, {.size = ui.Size()}, [](std::string_view) {});
    ui.EndFrame();
    ui.BeginFrame({800, 600}, 1.f / 60);
    ui.OpenModal("Dialog");
    Check(ui.BeginModal("Dialog"), "open image modal");
    const auto modal = ui.Image({35}, {50, 50});
    ui.EndModal();
    ui.EndFrame();
    Check(ui.ImageContains(modal, modal.bounds.position), "modal blocked its own image");
    Check(free.size.x() >= 800 && free.size.y() > 400, "legacy centre occupied");
}

void TestPanelReplacement()
{
    Scene scene;
    auto& ui = scene.ui;
    kiki::DockSpace space("replace");
    space.Register("view", kiki::Dock::Center);
    space.Register("other", kiki::Dock::Center);
    kiki::ImageRegion image;
    uint64_t name{};
    auto draw = [&](std::string_view value, bool edit)
    {
        space.Draw(
            ui,
            {.size = ui.Size()},
            [&](std::string_view)
            {
                name = ui.Id("Name");
                if (edit) ui.Focus(name);
                Check(ui.InputText("Name", value).value == value, "replacement inherited a text buffer");
                image = ui.Image({1}, {100, 100});
            });
        ui.EndFrame();
    };
    auto replace = [&]
    {
        space.Remove(ui, "view");
        space.Register("view", kiki::Dock::Center);
        space.Select(ui, "view");
    };
    ui.BeginFrame({800, 600}, 1.f / 60);
    draw("old", true);
    ui.Move({750, 500});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    ui.BeginFrame({800, 600}, 1.f / 60);
    replace();
    draw("new", false);
    replace();
    ui.Move(image.clip.position + Vec2f{10, 10});
    ui.Mouse(ButtonId::Right, true);
    ui.BeginFrame({800, 600}, 1.f / 60);
    draw("latest", false);
    Check(!ui.ImagePressed(image, ButtonId::Right), "replacement inherited a press on a retired image");
    ui.Mouse(ButtonId::Right, false);
    ui.BeginFrame({800, 600}, 1.f / 60);
    ui.Focus(name);
    replace();
    Check(name && !ui.Focused(name), "replacement inherited focus assigned before drawing");
    draw("fresh", false);
}

void TestPanelLifetime()
{
    Scene scene;
    auto& ui = scene.ui;
    kiki::DockSpace space("views");
    using kiki::Dock;
    space.Register("first", Dock::Center, "View");
    space.Register("second", Dock::Center, "View");
    space.Register("third", Dock::Right, "Other");
    std::vector<std::string> shown;
    uint64_t field{};
    auto frame = [&]
    {
        shown.clear();
        ui.BeginFrame({800, 600}, 1.f / 60);
        space.Draw(
            ui,
            {.size = ui.Size()},
            [&](std::string_view id)
            {
                shown.emplace_back(id);
                if (id == "second")
                {
                    field = ui.Id("Hold");
                    ui.Button("Hold");
                }
            });
        return ui.EndFrame();
    };
    space.Select(ui, "second");
    const auto saved = space.SaveLayout();
    space.SetTitle("second", "Camera");
    auto list = frame();
    Check(
        space.SaveLayout() == saved && std::ranges::count(list, "Camera", &kiki::Draw::text) == 1,
        "title changed panel identity");
    auto press = [&](std::string_view label)
    {
        auto item = std::ranges::find(list, label, &kiki::Draw::text);
        Check(item != list.end(), "missing panel control");
        ui.Move(item->bounds.position + Vec2f{2, 2});
        ui.Mouse(ButtonId::Left, true);
        frame();
        Check(ui.IsActive(), "press did not capture");
    };
    press("Hold");
    Check(ui.Focused(field), "button did not focus");
    space.Redock(ui, "second", Dock::Right);
    Check(space.Location("second") == Dock::Right, "wrong dock after redock");
    Check(!ui.IsActive() && !ui.Focused(field), "redock retained focus");
    ui.Mouse(ButtonId::Left, false);
    list = frame();
    Check(
        std::ranges::find(shown, "second") != shown.end() && std::ranges::find(shown, "first") != shown.end(),
        "redock did not select");
    press("Camera");
    space.Remove(ui, "second");
    Check(!ui.IsActive(), "removed tab retained capture");
    ui.Move({350, 250});
    ui.Mouse(ButtonId::Left, false);
    list = frame();
    Check(
        space.Visible("third") && !space.SaveLayout().contains("Float") && !space.SaveLayout().contains("second"),
        "removed tab moved its successor");
    space.Register("second", Dock::Center, "Camera");
    Check(space.LoadLayout(saved) && space.Visible("second"), "saved selection did not follow ID");
    space.Select(ui, "first");
    list = frame();
    press("Camera");
    space.Remove(ui, "first");
    ui.Move({350, 250});
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(space.SaveLayout().contains("\"second\" Float"), "removing a sibling broke the drag");
    frame();
    ui.Move({360, 260});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(!space.Visible("second"), "collapsed panel counted as visible");
    space.Select(ui, "second");
    frame();
    Check(space.Visible("second"), "did not reopen collapsed panel");
    Check(space.Location("second") == Dock::Floating, "missing floating location");
    ui.Move({380, 320});
    ui.Mouse(ButtonId::Right, true);
    frame();
    Check(ui.OverlayCapturesMouse(), "floating panel did not capture");
    space.Remove(ui, "second");
    ui.Move({10, 10});
    frame();
    Check(!ui.OverlayCapturesMouse(), "removed float retained pointer");
    ui.Mouse(ButtonId::Right, false);
    space.Register("first", Dock::Center);
    space.Redock(ui, "third", Dock::Center);
    list = frame();
    press("Other");
    space.Remove(ui, "first");
    Check(!ui.IsActive(), "lost centre left a captured tab");
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(space.SaveLayout().contains("\"third\" Right"), "last centre did not restore side panel");
    space.Remove(ui, "third");
    frame();
    Check(shown.empty(), "empty dock drew a panel");
    space.Register("first", Dock::Center);
    space.Register("second", Dock::Center);
    frame();
    ui.Move({15, 15});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    space.Remove(ui, "first");
    frame();
    Check(!ui.MouseClicked(ButtonId::Left), "queued press reached replacement panel");
    space.Register("hidden", Dock::Center);
    list = frame();
    auto hold = std::ranges::find(list, "Hold", &kiki::Draw::text);
    Check(hold != list.end(), "missing active tab");
    ui.Move(hold->bounds.position + Vec2f{2, 2});
    ui.Mouse(ButtonId::Left, true);
    space.Remove(ui, "hidden");
    frame();
    Check(ui.Held(field), "removing a hidden tab lost a content press");
    ui.Move({900, 900});
    space.Register("other", Dock::Center);
    space.Select(ui, "other");
    Check(!ui.WantsMouse(), "hidden content kept pointer capture");
    ui.Mouse(ButtonId::Left, false);
    frame();
    space.Register("last", Dock::Center);
    list = frame();
    const auto second = std::ranges::find(list, "second", &kiki::Draw::text);
    Check(second != list.end(), "missing second tab");
    ui.Move(second->bounds.position + Vec2f{2, 2});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    space.Remove(ui, "last");
    frame();
    Check(space.Visible("second"), "hidden sibling swallowed tab press");
    space.Remove(ui, "other");
    ui.Focus(field);
    space.Remove(ui, "second");
    Check(!ui.Focused(field), "removed panel retained programmatic focus");
    frame();
    Check(!ui.WantsMouse(), "empty centre still captured the pointer");
    space.Register("left", Dock::Left);
    frame();
    ui.Move({161, 100});
    ui.Mouse(ButtonId::Left, true);
    frame();
    Check(ui.IsActive(), "divider did not capture");
    space.Remove(ui, "left");
    Check(!ui.IsActive(), "removed divider retained capture");
    ui.Mouse(ButtonId::Left, false);
    frame();
    space.Register("A", Dock::Center);
    space.Register("B", Dock::Right);
    space.Register("C", Dock::Right);
    list = frame();
    const auto c = std::ranges::find(list, "C", &kiki::Draw::text);
    Check(c != list.end(), "missing destination tab");
    ui.Move(c->bounds.position + Vec2f{2, 2});
    ui.Mouse(ButtonId::Left, true);
    ui.Mouse(ButtonId::Left, false);
    space.Redock(ui, "A", Dock::Right);
    frame();
    Check(space.Visible("A"), "redock redirected a stale tab click");
    list = frame();
    press("C");
    ui.Mouse(ButtonId::Left, false);
    ui.Move({20, 500});
    ui.Mouse(ButtonId::Left, true);
    ui.BeginFrame({800, 600}, 1.f / 60);
    space.Remove(ui, "C");
    space.Register("C", Dock::Right);
    space.Draw(ui, {.size = ui.Size()}, [](std::string_view) {});
    ui.EndFrame();
    Check(space.Visible("A"), "replacement inherited tab release");
    ui.Mouse(ButtonId::Left, false);
    Check(
        space.LoadLayout("layout1 .2 .24 .24\n\"B\" Float 0 100 100 200 200\n\"C\" Float 0 100 100 200 200"),
        "overlap setup");
    ui.Move({170, 170});
    frame();
    frame();
    ui.BeginFrame({800, 600}, 1.f / 60);
    space.Remove(ui, "C");
    Check(ui.WantsMouse() && ui.OverlayCapturesMouse(), "removing front panel exposed covered viewport");
    space.Remove(ui, "B");
    Check(!ui.OverlayCapturesMouse(), "last float retained capture");
    ui.EndFrame();
}

void TestDockSpace()
{
    Scene scene;
    auto& ui = scene.ui;
    kiki::DockSpace first("project"), second("preview");
    for (auto* space : {&first, &second})
    {
        space->Register("Assets", kiki::Dock::Left);
        space->Register("Log", kiki::Dock::Bottom);
    }
    auto frame = [&]
    {
        ui.BeginFrame({800, 600}, 1.f / 60.f);
        auto draw = [&](std::string_view name)
        {
            ui.Text(name == "Assets" ? "Files" : "Entries");
        };
        first.Draw(ui, {.position = {}, .size = {400, 600}}, draw);
        second.Draw(ui, {.position = {400, 0}, .size = {400, 600}}, draw);
        return ui.EndFrame();
    };
    ui.BeginFrame({800, 600}, 1.f / 60.f);
    auto root = ui.Id("root");
    bool rejected = false;
    try
    {
        first.Draw(
            ui,
            {.position = {}, .size = {400, 600}},
            [&](std::string_view) { first.Register("New", kiki::Dock::Left); });
    }
    catch (const std::logic_error&)
    {
        rejected = true;
    }
    Check(rejected && root == ui.Id("root"), "throwing panel corrupted window scopes");
    ui.EndFrame();
    auto list = frame();
    Check(std::ranges::count(list, "Files", &kiki::Draw::text) == 2, "dock spaces shared pane IDs");
    const auto before_drag = first.SaveLayout();
    ui.Move({15, 15});
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.Move({220, 200});
    ui.LoseFocus();
    frame();
    Check(!first.TakeLayoutChange() && first.SaveLayout() == before_drag, "focus loss committed a drag");
    Check(
        first.LoadLayout("layout1 .2 .24 .24\n\"Log\" Float 0 120 130 230 180\n\"Missing\" Left 0 1 1 80 80"),
        "legacy layout rejected");
    auto saved = first.SaveLayout();
    Check(!first.LoadLayout("layout1 .2 .24 .24\n\"Log\" Left 1 1 1 -2 80"), "bad size accepted");
    Check(first.SaveLayout() == saved, "broken layout mutated workspace");
    ui.Move({150, 210});
    frame();
    Check(ui.OverlayCapturesMouse(), "new floating window did not capture mouse");
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.Move({700, 300});
    frame();
    Check(ui.OverlayCapturesMouse(), "pointer drag leaked through overlay");
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(!ui.OverlayCapturesMouse(), "overlay captured pointer after release");

    for (auto button : {ButtonId::Right, ButtonId::Middle})
    {
        ui.Move({150, 210});
        ui.Mouse(button, true);
        ui.Move({700, 300});
        frame();
        Check(ui.OverlayCapturesMouse(), "same-frame motion changed drag owner");
        ui.Mouse(button, false);
        frame();
    }
    first.Reset();
    frame();
    Check(first.TakeLayoutChange() && !first.TakeLayoutChange(), "layout notifications not coalesced");
    Check(first.LoadLayout("layout1 .2 .24 .24\n\"Log\" Float 0 300 230 230 180"), "replacement layout rejected");
    frame();
    Check(first.SaveLayout().contains("Float 0 300 230"), "stale window overrode restored position");
    ui.Move({311, 241});
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.Mouse(ButtonId::Left, false);
    list = frame();
    auto background = std::ranges::find_if(
        list,
        [&](const auto& cmd)
        { return cmd.bounds.position == Vec2f{300, 230} && cmd.color == ui.Get(kiki::style::Panel); });
    Check(background != list.end() && background->bounds.size.y() < 40, "collapsed window kept its old background");
    ui.Move({330, 320});
    frame();
    Check(!ui.OverlayCapturesMouse(), "collapsed window blocked scene");
}

void TestWrappedText()
{
    Scene scene;
    auto& ui = scene.ui;
    auto& draws = scene.Frame(
        [&]
        {
            const float width = ui.Measure("12345").x() + 2 * ui.Pixels(kiki::style::LabelPadding);
            ui.SetNextWidth(width);
            const float start = ui.Cursor().y();
            ui.WrappedText("one two\r\n\n1234é5678");
            Check(std::abs(ui.Cursor().y() - start - 6 * ui.LineHeight()) < .001f, "lost wrapped text line break");
        });
    constexpr std::array<std::string_view, 5> lines{"one", "two", "1234", "é567", "8"};
    size_t index = 0;
    for (const auto& draw : draws)
    {
        if (draw.text.empty() || draw.text == "Inspector") continue;
        Check(index < lines.size() && lines[index] == draw.text, "incorrect word or UTF-8 boundary");
        ++index;
    }
    Check(index == lines.size(), "missing wrapped text");
}

void TestWindowLayers()
{
    Scene scene;
    auto& ui = scene.ui;
    std::string pressed;
    auto frame = [&]
    {
        ui.BeginFrame({800, 600}, 1.f / 60.f);
        auto window = [&](std::string_view name, float x, bool fixed)
        {
            ui.BeginWindow(name, {.position = {x, 0}, .size = {300, 300}, .fixed = fixed});
            auto id = ui.Id("content");
            ui.Interact(id, {.position = {x, 40}, .size = {300, 200}});
            if (ui.Pressed(id)) pressed = name;
            ui.EndWindow();
        };
        // Deliberately submit the background last, as happens with a restored layout.
        window("Front", 100, false);
        window("Other", 200, false);
        window("Dock", 0, true);
        auto& list = ui.EndFrame();
        std::string titles;
        for (auto& draw : list)
        {
            if (draw.text == "Front" || draw.text == "Other" || draw.text == "Dock") titles += draw.text;
        }
        return titles;
    };
    auto click = [&](float x, std::string_view expected)
    {
        pressed.clear();
        ui.Move({x, 100});
        ui.Mouse(ButtonId::Left, true);
        frame();
        Check(pressed == expected, "overlap routed to wrong window");
        ui.Mouse(ButtonId::Left, false);
        return frame();
    };
    Check(frame() == "DockFrontOther", "new fixed pane covered existing windows");
    Check(click(150, "Front") == "DockOtherFront", "floating click did not raise within its layer");
    Check(click(50, "Dock") == "DockOtherFront", "background click buried a floating window");
    click(250, "Front");
    ui.OpenModal("Modal");
    ui.BeginFrame({800, 600}, 1.f / 60.f);
    Check(ui.BeginModal("Modal"), "modal not open");
    ui.EndModal();
    ui.BeginWindow("Late");
    ui.EndWindow();
    std::string last;
    for (auto& draw : ui.EndFrame())
    {
        if (!draw.text.empty()) last = draw.text;
    }
    Check(last == "Modal", "new floating window covered modal");
}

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
    {
        ui.Mouse(ButtonId::Left, false);
    }
    else
    {
        ui.Keyboard(Key::Escape, true);
    }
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
        TestKeyboardEvents();
        TestMarkdownFeatures();
        TestWindowLayers();
        TestRelease();
        TestCenter();
        TestPanelReplacement();
        TestPanelLifetime();
        TestDockSpace();
        TestWrappedText();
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
