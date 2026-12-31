# Kiki UI

Kiki is a C++23 widget library. Link the `kiki` module for a CPU-only interface with an `edt` dependency.
Link `klvk` for an application that supplies window events, font measurement, texture registration and Vulkan
drawing. Both use [`kiki::Context`](../kiki/code/public/kiki/ui.hpp). Each context owns its widget tree, input
state and theme.

## Create a panel once

In a `klvk::Application`, call the base `Initialize()` first. Create the widgets there and store handles to
any that need later updates. This example keeps the simulation speed in the application.

```cpp
#include <kiki/ui.hpp>
#include <klvk/application.hpp>

class Simulation : public klvk::Application
{
    float speed_ = 1.f;
    kiki::Handle<kiki::Slider<float>> speed_control_;

    void Initialize() override
    {
        klvk::Application::Initialize();
        auto& tree = GetUi().tree;
        const auto window = tree.Create<kiki::Window>("Simulation");
        auto& panel = tree.Get(window);
        speed_control_ = panel.Add<kiki::Slider<float>>("Speed");

        auto& slider = tree.Get(speed_control_);
        slider.SetRange({0.f, 10.f});
        slider.SetValue(speed_);
        slider.OnEdit([this](const kiki::EditResult<float>& edit)
        {
            if (edit.changed) speed_ = edit.value;
        });

        const auto reset = panel.Add<kiki::Button>("Reset");
        tree.Get(reset).OnClick([this]
        {
            speed_ = 1.f;
            GetUi().tree.Get(speed_control_).SetValue(speed_);
        });
    }
};
```

The [tree](../kiki/code/public/kiki/tree.hpp) owns the panel and its children. `Destroy(window)` retires
the whole subtree. Use `Find(handle)` for optional lookups. A stale handle or a handle from a different tree
returns null, and `Get(handle)` throws in those cases. Do not capture references to local variables in stored
callbacks. A widget can outlive the call that created it.

Kiki processes the tree at the end of the UI frame. Callbacks can update application state for the next tick.
`SetValue` synchronizes a widget without firing its edit callback. For an inspector, remember the original
value on `began`, preview changes on `changed`, and create one undo record on `committed`. Discard the
transaction on `cancelled`. Check these fields separately because a single event may start and complete an edit.

## Compose controls during a frame

You can also call context methods in `Tick()`. They return the proposed value to the caller immediately.
For example, these controls edit application members `enabled_` and `count_` of types `bool` and `unsigned`.

```cpp
auto& ui = GetUi();
if (ui.BeginWindow("Emitter"))
{
    ui.Checkbox("Enabled", enabled_).Apply(enabled_);
    ui.BeginDisabled(!enabled_);
    ui.Slider("Count", count_, 1u, 1000u).Apply(count_);
    ui.EndDisabled();
}
ui.EndWindow();
```

Always call `EndWindow()`, including when the window is collapsed. Give repeated controls distinct identities
with `PushId` and `PopId`. For a list that can be reordered, use a persistent object identifier instead of a
row number. A label like `X##position` displays only `X`. Use `Play###playback` and `Pause###playback` for
a button whose caption changes while its identity stays the same.

- Use `Row` and `Column` containers for persistent groups. For large, fixed-height collections, `VirtualList`
  takes a row count, viewport size, row height and a callback that paints a row by index.
- Use `SameLine()` to place the next control beside the previous one. `BeginTable` takes relative column
  weights. The first cell is ready immediately. Call `NextColumn()` to advance and `EndTable()` to finish.
- Set `Context::theme` colors per context. `SetScale` adjusts the UI scale. Pair `PushFontScale` with
  `PopFontScale` to change text size locally.
- Use `WantsMouse()` and `WantsKeyboard()` before acting on [input](input-events-timers.md) in the scene.
  `WantsText()` reports text entry. Use framebuffer pixels for cursor and window positions.

The klvk helpers `SimpleTypeWidget` and `TransformWidget` compose controls for reflected values and transforms.
Their first argument is a reference to the context.

## Build a custom widget

Derive from `kiki::Widget` and implement `Paint`. Use `Measure` to report a custom preferred size.
Call `InvalidateLayout()` if a property changes that size. A composite can use the same context methods as
application code. This example displays a meter with a colored label.

```cpp
class Meter final : public kiki::Widget
{
public:
    using Widget::Widget;
    float fraction = 0.f;

private:
    kiki::Vec2f Measure(kiki::Context& ui) override
    {
        return {ui.Measure(GetLabel()).x(), 2.f * ui.LineHeight()};
    }

    void Paint(kiki::Context& ui) override
    {
        ui.Text(GetLabel(), ui.theme.text);
        ui.Progress(fraction, "");
    }
};
```

Add it with `panel.Add<Meter>("Load")` and update its fraction through the tree. For a custom interactive
surface, reserve space with `Item`, pass the ID and bounds to `Interact`, then draw using `Fill` and `Label`.

## Rendering and lifetime

The application supplies the context to `Tick()`. At the end of the scene pass it prepares the draw list,
uploads glyphs and renders the UI in a color-only pass. [Captures](diagnostics.md) with `include_ui` disabled
read the image before this pass. Interactive runs save window settings beside the executable with a
`.kiki` suffix. Recorded runs include the initial settings for replay.

To show a sampled image, keep a `klvk::RegisteredUiTexture` constructed with `GetUiRenderer()` and the image
view. Pass its `GetId()` and a display size to `ui.Image`. Keep the registration alive through drawing and
the underlying Vulkan image and view alive until every frame referencing them completes. Use
`klvk::TextureViewer` for interactive inspection, as in the [text example](../examples/text/code/private/text_example.cpp).

For a standalone host, provide a `kiki::Font` implementation with `Measure` and attach it with `SetFont`.
Keep it alive while the context uses it. Forward pointer, wheel, keyboard and Unicode character events before
`BeginFrame(framebuffer_size, delta_seconds)`. Submit controls and consume the [draw list](../kiki/code/public/kiki/draw.hpp)
returned by `EndFrame()` before the next frame. Preserve drawing order and apply each command's clip rectangle.
Texture identifiers belong to the renderer that registered them.

## Validation

Use `GetUi().tree.Stats()` to inspect the number of widgets measured and painted in a frame.
`GetUiRenderer().GetQuadCount()` and `GetUiRenderer().GetDrawCallCount()` expose the geometry and batching costs.

Run `yae run kiki_test` from a project consuming klvk. See the [gallery and benchmark](kiki-gallery.md)
for interactive and performance checks.
