#include <kiki/markdown.hpp>
#include <kiki/text_area.hpp>
#include <kiki/ui.hpp>
#include <klvk/application.hpp>
#include <klvk/error_handling.hpp>
#include <klvk/kiki/style.hpp>
#include <klvk/window.hpp>

namespace
{
constexpr std::string_view kGuide = R"md(# Orbital field guide
A short flight manual for the **Peregrine**. Edit the source to update this preview.

---

## 01   Set a course
1. Select a destination on the navigation chart.
2. Press `Space` to pause the simulation.
3. Adjust **velocity** until the projected orbit closes.

> Keep a little fuel in reserve. The return trip is *never* quite as short as it looks.

## 02   Read the instruments
- **Cyan** marks the predicted flight path.
- **Amber** marks the next manoeuvre.

```cpp
auto orbit = PredictOrbit(position, velocity);
chart.Draw(orbit);
```

[Open the launch checklist](checklist)  →)md";

constexpr std::string_view kChecklist = R"md(# Launch checklist
[Return to the field guide](guide)

---

## Before ignition
- ~~Release the docking clamps~~
- Confirm that the crew is aboard.
- Set the autopilot to `Standby`.

> **Flight control** is ready. Wait for the green signal before starting the engines.

## Countdown
```
T-10    Switch to internal power
T-03    Start the main engines
T+00    Lift off
```
)md";

class MarkdownEditor final : public klvk::Application
{
    void Initialize() override
    {
        klvk::Application::Initialize();
        GetWindow().SetTitle("Kiki | Live Markdown");
        GetWindow().SetSize(1360, 820);
        SetClearColor({.047f, .064f, .095f, 1.f});
        paper_ = klvk::KikiStyleSchema{}.Load(GetContentDir() / "markdown" / "paper.json");
        auto& tree = GetUi().tree;
        source_ = tree.Create<kiki::Window>("Markdown source");
        preview_ = tree.Create<kiki::Window>("Live preview");
        auto& source = tree.Get(source_);
        auto& row = tree.Get(source.Add<kiki::Row>());
        home_ = row.Add<kiki::Button>("Field guide");
        launch_ = row.Add<kiki::Button>("Checklist");
        selected_.Set(kiki::style::Field, {.r = 24, .g = 95, .b = 114})
            .Set(kiki::style::Text, {.r = 243, .g = 255, .b = 255})
            .Set(kiki::style::Hover, {.r = 27, .g = 114, .b = 137});
        tree.Get(home_).SetStyleOverride(selected_);
        tree.Get(home_).OnClick([this] { SwitchPage(false); });
        tree.Get(launch_).OnClick([this] { SwitchPage(true); });
        tree.Get(row.Add<kiki::Checkbox>("Paper"))
            .OnEdit([this](const kiki::EditResult<bool>& edit) { paper_requested_ = edit.value; });
        editor_ = source.Add<kiki::TextArea>("source", guide_);
        auto& editor = tree.Get(editor_);
        editor.SetStyleOverride(kiki::Style{}.Set(kiki::style::FontSize, 15.f).Set(kiki::style::LineHeight, 1.45f));
        editor.OnChange([this](std::string_view text) { Preview(text); });
        Preview(guide_);
    }
    void Tick() override
    {
        klvk::Application::Tick();
        auto& ui = GetUi();
        if (paper_requested_ != paper_active_)
        {
            paper_active_ = paper_requested_;
            ui.SetStyleOverride(paper_active_ ? paper_ : kiki::Style{});
        }
        if (requested_page_ != checklist_active_)
        {
            checklist_active_ = requested_page_;
            ui.tree.Get(home_).SetStyleOverride(checklist_active_ ? kiki::Style{} : selected_);
            ui.tree.Get(launch_).SetStyleOverride(checklist_active_ ? selected_ : kiki::Style{});
            auto& editor = ui.tree.Get(editor_);
            editor.SetText(checklist_active_ ? checklist_ : guide_);
            Preview(editor.GetText());
        }
        const bool stack = ui.Size().x() < 760;
        constexpr float gap = 10;
        auto size = ui.Size() - kiki::Vec2f{2 * gap, 2 * gap};
        const size_t axis = stack ? 1 : 0;
        size[axis] = (size[axis] - gap) * .5f;
        kiki::Vec2f position{gap, gap};
        for (auto handle : {source_, preview_})
        {
            auto& options = ui.tree.Get(handle).Options();
            options = {.position = position, .size = size, .fixed = true, .save = false};
            position[axis] += size[axis] + gap;
        }
    }
    void SwitchPage(bool checklist)
    {
        (checklist_active_ ? checklist_ : guide_) = GetUi().tree.Get(editor_).GetText();
        requested_page_ = checklist;
    }
    void Preview(std::string_view text)
    {
        auto& tree = GetUi().tree;
        auto& panel = tree.Get(preview_);
        if (tree.Get(editor_).ScrollOffset() <= 0) panel.ScrollToTop();
        tree.Destroy(document_.root);
        document_ = kiki::BuildMarkdown(
            panel,
            text,
            [this](std::string_view target)
            {
                if (target == "checklist" || target == "guide") SwitchPage(target == "checklist");
            });
    }
    kiki::Handle<kiki::Window> source_, preview_;
    kiki::Handle<kiki::TextArea> editor_;
    kiki::MarkdownTree document_;
    kiki::Handle<kiki::Button> home_, launch_;
    kiki::Style paper_, selected_;
    std::string guide_{kGuide}, checklist_{kChecklist};
    bool paper_requested_{}, paper_active_{}, requested_page_{}, checklist_active_{};
};
void Run(int argc, char** argv)
{
    MarkdownEditor app;
    app.RunWithArguments(argc, argv);
}
}  // namespace
int main(int argc, char** argv)
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Run, argc, argv);
}
