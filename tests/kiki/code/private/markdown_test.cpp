#include "kiki/markdown.hpp"

#include <array>
#include <cmath>
#include <cstdint>
#include <iostream>
#include <limits>
#include <stdexcept>
#include <string>

#include "kiki/text_area.hpp"
#include "kiki/ui.hpp"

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
    size_t calls{};
    kiki::Vec2f Measure(std::string_view text, float size) override
    {
        ++calls;
        return {static_cast<float>(text.size()) * size / 2.f, size};
    }
};

void TestStyles()
{
    struct Marker final : kiki::Widget
    {
        explicit Marker(kiki::StyleKey<unsigned> key) : key_(key) {}
        kiki::Vec2f Measure(kiki::Context& ui) override { return {static_cast<float>(ui.Get(key_)), ui.LineHeight()}; }
        void Paint(kiki::Context& ui) override
        {
            size = ui.Get(key_);
            color = ui.Get(kiki::style::Text);
            ui.Text("custom");
        }
        kiki::StyleKey<unsigned> key_;
        unsigned size{};
        kiki::Color color{};
    };
    kiki::StyleKey<unsigned> count(1);
    kiki::Context ui;
    auto& tree = ui.tree;
    auto& panel = tree.Get(tree.Create<kiki::Window>("Styles"));
    auto& group = tree.Get(panel.Add<kiki::Column>());
    auto& child = tree.Get(group.Add<Marker>(count));
    auto& sibling = tree.Get(group.Add<Marker>(count));
    auto& outside = tree.Get(panel.Add<Marker>(count));
    auto frame = [&]
    {
        ui.BeginFrame({600, 500}, .016f);
        ui.EndFrame();
        return tree.Stats().measured;
    };
    const kiki::Color base{.r = 1, .g = 2, .b = 3}, app{.r = 5, .g = 6, .b = 7}, parent{.r = 7, .g = 8, .b = 9},
        local{.r = 10, .g = 11, .b = 12};
    ui.SetDefaultStyle(kiki::Style{}.Set(count, 2).Set(kiki::style::Text, base));
    kiki::Style custom;
    custom.Set(count, 3).Set(kiki::style::Text, app);
    ui.SetStyleOverride(custom);
    custom.Set(count, 4).Set(kiki::style::Text, parent);
    group.SetStyleOverride(custom);
    child.SetStyleOverride(kiki::Style{}.Set(kiki::style::Text, local));
    frame();
    Check(child.size == 4 && child.color == local && sibling.size == 4 && sibling.color == parent, "cascade");
    Check(
        outside.size == 3 && outside.color == app && child.PreferredSize().x() > 3.5f,
        "scope leak or different measurement");
    Check(frame() == 0, "warm frame remeasured");
    child.SetStyleOverride({});
    group.SetStyleOverride(custom.Unset(kiki::style::Text));
    Check(frame() == 0 && child.color == app && sibling.color == app, "paint-only update changed layout");
    ui.SetStyleOverride(ui.StyleOverride().Set(kiki::style::Text, parent));
    Check(frame() == 0 && child.color == parent, "global paint change failed");
    group.SetStyleOverride({});
    Check(frame() == 4 && child.size == 3 && sibling.size == 3, "subtree invalidation");
    ui.SetStyleOverride({});
    Check(frame() == 5 && child.size == 2 && outside.color == base, "reset to default");
    ui.SetDefaultStyle(kiki::Style{}.Set(kiki::style::Text, local));
    Check(frame() == 5 && child.size == 1 && child.color == local, "default replacement");
    try
    {
        auto guard = ui.WithStyle(kiki::Style{}.Set(count, 42));
        Check(ui.Get(count) == 42, "immediate scope");
        Check(frame() == 5 && frame() == 0 && outside.size == 42, "outer style layout caching");
        auto inner = ui.WithStyle(kiki::Style{}.Set(count, 53));
        Check(ui.Get(count) == 53, "nested scope");
        custom.Set(kiki::style::FontSize, std::numeric_limits<float>::infinity());
        Check(false, "accepted invalid property");
    }
    catch (const std::invalid_argument&)
    {
    }
    Check(frame() == 5 && outside.size == 1, "outer style layout removal");
    Check(ui.Get(count) == 1 && !custom.Find(kiki::style::FontSize), "exception left a style applied");
}

void TestLiveMarkdown()
{
    FixedFont font;
    kiki::Context ui;
    ui.SetFont(font);
    auto& tree = ui.tree;
    auto& source = tree.Get(tree.Create<kiki::Window>(
        "Source",
        kiki::WindowOptions{.position = {}, .size = {200, 180}, .fixed = true, .title = false}));
    auto& preview = tree.Get(tree.Create<kiki::Window>(
        "Preview",
        kiki::WindowOptions{.position = {210, 0}, .size = {280, 300}, .fixed = true, .title = false}));
    auto& editor = tree.Get(source.Add<kiki::TextArea>("text", "guide"));
    auto document = kiki::BuildMarkdown(preview, editor.GetText());
    size_t changes = 0;
    editor.OnChange(
        [&](std::string_view text)
        {
            if (editor.ScrollOffset() <= 0) preview.ScrollToTop();
            tree.Destroy(document.root);
            document = kiki::BuildMarkdown(preview, text);
            ++changes;
        });
    auto frame = [&]() -> const kiki::DrawList&
    {
        ui.BeginFrame({500, 350}, .016f);
        return ui.EndFrame();
    };
    auto press = [&](Key key)
    {
        ui.Keyboard(key, true);
        frame();
        ui.Keyboard(key, false);
        frame();
    };
    frame();
    ui.Move({11, 14});
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.Mouse(ButtonId::Left, false);
    frame();
    ui.Character('#');
    ui.Character(' ');
    auto& draws = frame();
    Check(editor.GetText() == "# guide" && ui.WantsText(), "click and type");
    Check(
        std::ranges::any_of(draws, [](const auto& d) { return d.text == "guide" && d.pixel_size > 20; }),
        "same-frame live preview");
    press(Key::End);
    press(Key::Enter);
    ui.Character(U'é');
    frame();
    Check(editor.GetText() == "# guide\né", "Enter and Unicode");
    press(Key::Backspace);
    Check(editor.GetText() == "# guide\n", "UTF-8 backspace");
    ui.Keyboard(Key::LeftCtrl, true);
    press(Key::A);
    ui.SetClipboard("**First**\r\n\n- Second");
    press(Key::V);
    ui.Keyboard(Key::LeftCtrl, false);
    frame();
    Check(editor.GetText() == "**First**\n\n- Second" && document.blocks.size() == 2, "paste multiline");
    press(Key::UpArrow);
    ui.Character(U'x');
    frame();
    Check(editor.GetText() == "**First**\nx\n- Second", "vertical navigation");
    auto before = changes;
    frame();
    frame();
    Check(changes == before && tree.Stats().measured == 0, "idle editor rebuilt the preview");
    press(Key::Escape);
    Check(editor.GetText() == "guide" && !ui.WantsText(), "cancel multiline edit");
    auto tap = [&](Key key)
    {
        ui.Keyboard(key, true);
        ui.Keyboard(key, false);
    };
    auto ctrl = [&](Key key)
    {
        ui.Keyboard(Key::LeftCtrl, true);
        tap(key);
        ui.Keyboard(Key::LeftCtrl, false);
    };
    auto focus = [&]
    {
        ui.Move({11, 14});
        ui.Mouse(ButtonId::Left, true);
        ui.Mouse(ButtonId::Left, false);
        frame();
    };
    focus();
    ctrl(Key::A);
    ui.Character(U'X');
    tap(Key::Enter);
    tap(Key::Enter);
    ui.Character(U'Y');
    frame();
    Check(editor.GetText() == "X\n\nY", "same-frame input lost modifier, order or repeated Enter");
    source.SetVisible(false);
    frame();
    source.SetVisible(true);
    focus();
    ui.Character(U'Z');
    frame();
    press(Key::Escape);
    Check(editor.GetText() == "X\n\nY", "escape discarded earlier session");
    source.Options().size.x() = 87;
    editor.SetText("abcdefghijklmnop");
    focus();
    tap(Key::End);
    ui.Character(U'!');
    frame();
    Check(editor.GetText() == "abcdefgh!ijklmnop", "End split wrapped word at wrong offset");
    ui.Mouse(ButtonId::Left, true);
    frame();
    ui.Move({35, 14});
    ui.Mouse(ButtonId::Left, false);
    ctrl(Key::C);
    frame();
    Check(ui.Clipboard() == "abc", "lost final mouse selection");
    source.Options().size.x() = 200;
    ui.SetClipboard(std::string(2000, 'q'));
    ctrl(Key::A);
    ctrl(Key::V);
    frame();
    frame();  // The new scrollbar reduces the preview's available width.

    ctrl(Key::End);
    ui.Character(U'X');
    font.calls = 0;
    frame();
    Check(font.calls < 5000, "repeated full text layout");
    font.calls = 0;
    frame();
    Check(font.calls < 200, "cached layout was discarded");
    float previous = editor.ScrollOffset();
    source.Options().size.x() = 87;
    frame();
    Check(previous > 0 && editor.ScrollOffset() > previous, "focused caret lost on reflow");
    ui.Move({250, 60});
    ui.Wheel({0, -50});
    frame();
    ctrl(Key::A);
    ui.Character(U'Z');
    auto& reset = frame();
    Check(
        std::ranges::any_of(reset, [](const auto& d) { return d.text == "Z" && d.bounds.position.x() > 210; }),
        "blank preview after replacing scrolled document");
}

void TestMarkdown()
{
    FixedFont font;
    kiki::Context ui;
    ui.SetFont(font);
    auto& tree = ui.tree;
    auto& panel = tree.Get(tree.Create<kiki::Window>(
        "Reader",
        kiki::WindowOptions{.position = {}, .size = {500, 480}, .fixed = true, .title = false}));
    auto parsed = kiki::ParseMarkdown(
        "# Heading\r\n\r\n**Bold** and *soft* and `code`\n\n> Quote\n1. Step\n- Bullet\n---\n[Read more](next)");
    Check(
        parsed.size() == 7 && parsed.front().level == 1 && parsed.back().runs.front().url == "next",
        "owned markdown");
    Check(parsed[1].runs[0].style == kiki::TextStyle::Strong && parsed[3].marker == "1.", "inline and list parsing");
    std::string unfinished;
    for (size_t i = 0; i < 4096; ++i) unfinished += "[x](";
    const auto recovered = kiki::ParseMarkdown(unfinished + "[broken](oops [ok](next)");
    const auto& runs_after_error = recovered.at(0).runs;
    Check(
        runs_after_error.size() == 2 && runs_after_error.front().text == unfinished + "[broken](oops " &&
            runs_after_error.back().url == "next",
        "unfinished link consumed later markup");
    std::string url;
    kiki::MarkdownTree document;
    document = kiki::BuildMarkdown(
        panel,
        std::move(parsed),
        [&](std::string_view target)
        {
            tree.Destroy(document.root);
            document = kiki::BuildMarkdown(panel, "````\n**literal**\n```\n````");
            url = target;
        });
    using TextHandle = kiki::Handle<kiki::RichText>;
    auto heading = std::get<TextHandle>(document.blocks.front());
    tree.Get(heading).SetStyleOverride(kiki::Style{}.Set(kiki::style::Text, {.r = 1, .g = 2, .b = 3}));
    Check(std::holds_alternative<kiki::Handle<kiki::Separator>>(document.blocks[5]), "expected separator");
    auto frame = [&]() -> const kiki::DrawList&
    {
        ui.BeginFrame({500, 480}, 1.f / 60.f);
        return ui.EndFrame();
    };
    auto find = [](const kiki::DrawList& list, std::string_view text) -> const kiki::Draw&
    {
        auto it = std::ranges::find(list, text, &kiki::Draw::text);
        Check(it != list.end(), "missing Markdown run");
        return *it;
    };
    const auto& runs = frame();
    Check(find(runs, "Heading").color == kiki::Color{.r = 1, .g = 2, .b = 3}, "heading override");
    Check(find(runs, "Heading").pixel_size > find(runs, "Bold").pixel_size, "heading scale");
    for (auto expected : {"soft", "code", "Quote", "1.", "Step", "•", "Bullet"}) find(runs, expected);
    auto link = find(runs, "Read more").bounds;
    ui.Move(link.position + link.size * .5f);
    ui.Mouse(ButtonId::Left, true);
    frame();
    Check(url.empty(), "link fired on press");
    ui.Mouse(ButtonId::Left, false);
    frame();
    Check(url == "next", "link callback changed or lost destination");
    const auto& source = frame();
    find(source, "**literal**");
    find(source, "```");
    Check(!tree.Find(heading), "stale Markdown handle");
    tree.Destroy(document.root);
    auto& md = tree.Get(panel.Add<kiki::RichText>());
    md.SetRuns({{.text = "Longer than one line when narrow"}});
    md.SetWidth(90);
    auto lines = [&]
    {
        return std::ranges::count_if(frame(), [](const auto& run) { return !run.text.empty(); });
    };
    Check(lines() > 1, "Markdown failed to wrap");
    md.SetWidth(400);
    Check(lines() == 1, "Markdown failed to reflow");
    md.SetWidth(18);
    md.SetRuns({{.text = "ééé"}});
    Check(lines() == 3, "wrapping split a UTF-8 codepoint");
    for (auto& run : frame())
    {
        if (!run.text.empty()) Check(run.text == "é", "broken UTF-8 fragment");
    }
    md.SetWidth(400);
    constexpr auto broken = "Unclosed **text and [link](";
    md.SetRuns(kiki::ParseMarkdown(broken).front().runs);
    find(frame(), broken);
    md.SetVisible(false);
    kiki::BuildMarkdown(panel, "");
    Check(lines() == 0, "stale Markdown content");
}

void TestStyleBounds()
{
    FixedFont font;
    kiki::Context ui;
    ui.SetFont(font);
    auto& panel = ui.tree.Get(ui.tree.Create<kiki::Window>(
        "Short",
        kiki::WindowOptions{.position = {}, .size = {250, 80}, .fixed = true, .title = false}));
    auto frame = [&]() -> const kiki::DrawList&
    {
        ui.BeginFrame({500, 350}, .016f);
        return ui.EndFrame();
    };
    panel.SetStyleOverride(
        kiki::Style{}
            .Set(kiki::style::LabelPadding, 25.f)
            .Set(kiki::style::ButtonPadding, 0.f)
            .Set(kiki::style::RowGap, 20.f));
    panel.Add<kiki::Button>("Caption");
    panel.Add<kiki::Label>("Second");
    auto& last = ui.tree.Get(panel.Add<kiki::Separator>());
    last.SetStyleOverride(
        kiki::Style{}
            .Set(kiki::style::RowGap, 0.f)
            .Set(kiki::style::SeparatorThickness, 15.f)
            .Set(kiki::style::Field, {.r = 1, .g = 2, .b = 3}));
    auto& start = frame();
    const auto button = std::ranges::find(start, "Caption", &kiki::Draw::text);
    Check(button != start.end() && button->bounds.size.x() >= 56, "large inset clipped button");
    ui.Move({80, 30});
    ui.Wheel({0, -9});
    auto& end = frame();
    auto bottom = std::ranges::find(end, kiki::Color{.r = 1, .g = 2, .b = 3}, &kiki::Draw::color);
    Check(bottom != end.end() && bottom->clip.size.y() >= 15.f, "last child clipped by inherited gap");

    kiki::Context other;
    auto& collapsed = other.tree.Get(other.tree.Create<kiki::Window>(
        "Collapsed",
        kiki::WindowOptions{.position = {}, .fixed = true, .collapsed = true}));
    collapsed.SetStyleOverride(kiki::Style{}.Set(kiki::style::FontSize, 32.f));
    other.BeginFrame({500, 350}, .016f);
    other.EndFrame();
    other.Move({25, 45});
    Check(other.WantsMouse(), "collapsed title ignored local metrics");
    collapsed.SetStyleOverride(kiki::Style{}.Set(kiki::style::FontSize, 8.f));
    other.BeginFrame({500, 350}, .016f);
    other.EndFrame();
    other.Move({25, 21});
    Check(!other.WantsMouse(), "short collapsed title intercepted a click");
}

void TestRichLayout()
{
    FixedFont font;
    kiki::Context ui;
    ui.SetFont(font);
    auto& tree = ui.tree;
    auto& panel = tree.Get(tree.Create<kiki::Window>(
        "Layout",
        kiki::WindowOptions{.position = {}, .size = {440, 450}, .fixed = true, .title = false}));
    auto frame = [&]() -> const kiki::DrawList&
    {
        ui.BeginFrame({480, 480}, .016f);
        return ui.EndFrame();
    };
    auto tap = [&](Key key)
    {
        ui.Keyboard(key, true);
        ui.Keyboard(key, false);
        frame();
    };
    auto doc = BuildMarkdown(panel, "abcdef\n\nghijkl\n\n- item");
    tree.Get(doc.root).SetWidth(32);
    tree.Get(BuildMarkdown(panel, "").root).SetWidth(12);
    panel.Add<kiki::Label>("Sibling");
    const auto& list = frame();
    auto sibling = std::ranges::find(list, "Sibling", &kiki::Draw::text);
    Check(sibling != list.end() && sibling->bounds.size.x() > 32, "empty column leaked width");
    for (auto handle : doc.blocks)
    {
        Check(
            tree.Get(std::get<kiki::Handle<kiki::RichText>>(handle)).PreferredSize().x() <= 32,
            "document width ignored");
    }
    frame();
    const auto& text = tree.Get(std::get<kiki::Handle<kiki::RichText>>(doc.blocks.front()));
    Check(std::ranges::any_of(frame(), [](auto& draw) { return draw.text == "abcd"; }), "initial text wrapping");
    ui.PushFontScale(1.01f);
    Check(
        std::ranges::any_of(frame(), [](auto& draw) { return draw.text == "abc"; }),
        "stale layout after subpixel font change");
    ui.PopFontScale();
    panel.Options().size.x() = 80;
    panel.SetStyleOverride(kiki::Style{}.Set(kiki::style::WindowPadding, 40.f));
    frame();
    frame();
    frame();
    Check(tree.Stats().measured == 0 && text.PreferredSize().x() <= 0, "zero-width layout never settled");
    panel.Options().size.x() = 440;
    panel.SetStyleOverride({});
    frame();
    Check(text.PreferredSize().x() > 0, "zero-width layout failed to recover");
    tree.Destroy(doc.root);
    std::string target;
    auto links = BuildMarkdown(panel, "[abcdef](one)[b](two)", [&](std::string_view url) { target = url; });
    tree.Get(links.root).SetWidth(24);
    frame();
    tap(Key::Tab);
    tap(Key::Tab);
    tree.Get(links.root).SetWidth(100);
    frame();
    tap(Key::Enter);
    Check(target == "two", "reflow transferred keyboard focus to another link");
    auto atx = kiki::ParseMarkdown("##\n# Title ##\n### C#");
    Check(
        atx.size() == 3 && atx[0].level == 2 && atx[1].runs.at(0).text == "Title" && atx[2].runs.at(0).text == "C#",
        "ATX delimiters");
}

}  // namespace

void TestMarkdownFeatures()
{
    TestStyles();
    TestStyleBounds();
    TestRichLayout();
    TestMarkdown();
    TestLiveMarkdown();
}
