# Kiki UI

Kiki is a C++23 widget library. Link the `kiki` module for a CPU-only interface with an `edt` dependency.
Link `klvk` for an application that supplies window events, font measurement, texture registration and Vulkan
drawing. Both use [`kiki::Context`](../modules/kiki/code/public/kiki/ui.hpp). Each context owns its widget tree, input
state and styles.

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

The [tree](../modules/kiki/code/public/kiki/tree.hpp) owns the panel and its children. `Destroy(window)` retires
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
- `SetScale` adjusts the UI scale. Pair `PushFontScale` with
  `PopFontScale` to change text size locally.
- Use `WantsMouse()` and `WantsKeyboard()` before acting on [input](input-events-timers.md) in the scene.
  `WantsText()` reports text entry. Use framebuffer pixels for cursor and window positions.

The klvk helpers `SimpleTypeWidget` and `TransformWidget` compose controls for reflected values and transforms.
Their first argument is a reference to the context.

## Window ordering and diagnostics

Use `WindowOptions::fixed` for the background panes of a workspace. Floating windows stay above them,
and modals stay above both. A click raises a window within its own layer. Pointer targeting and painting
use the same ordering. A floating window's shadow is decorative and does not intercept input.

The default style exposes `palette.window_border`, `palette.window_shadow`, `metrics.window_border_width`
and `metrics.window_shadow_size` for floating windows and modals. Set either metric to zero to suppress
that decoration.

Applications get the floating klvk diagnostics window by default. A host with its own panels can call
`EmbedDiagnostics()` after `klvk::Application::Initialize()`. If it returns true, register a panel that calls
`DrawDiagnostics()` inside the host's Kiki window. Call it only when the panel is visible. The recorder
continues processing when another tab is selected. Scripted runs control availability with
`show_diagnostic_window`.

## Docking

Keep a `kiki::DockSpace` from `<kiki/dock_space.hpp>` alive across frames. Give each workspace a distinct ID.
Register panels once before restoring a layout. The callback runs for every visible panel. Draw the
application viewport in the returned centre rectangle.

```cpp
kiki::DockSpace workspace{"tools"};
workspace.Register("Objects", kiki::Dock::Left);
workspace.Register("Properties", kiki::Dock::Right);
workspace.Register("Log", kiki::Dock::Bottom);

// During a frame
auto viewport = workspace.Draw(ui, {{}, ui.Size()}, [&](std::string_view name) {
    if (name == "Log") ui.WrappedText("Waiting for events");
    else ui.Text(name);
});
```

Register a panel with `Dock::Center` to use the centre as a tabbed pane. While occupied, `Draw` returns
an empty rectangle. Drop a tab on the top strip of the centre to dock it there, even when the pane is empty.
Use `Register("camera-2", Dock::Center, "Camera")` to separate the layout ID from the caption.
The draw callback receives the ID. Captions may repeat and `SetTitle` changes the caption in place.
Between draws use `Select(ui, id)` to reveal a tab, `Redock(ui, id, Dock::Right)` to move it or
`Remove(ui, id)` to close it. Pass the same context used to draw the dock space. Recreate dynamic
panels before loading their saved layout.

Without a centre registration the remaining rectangle stays available to the application.

`ui.Image` returns the full bounds and the visible clip. After laying out all panels, use
`ui.ImageContains(image, point)` to check clipping and which window is on top. Use `ui.ImagePressed(image, button)`
for a press on the image. It checks both the panel on screen at the press and the current layout. The button
defaults to left. Use `ui.MousePressPosition(button)` to locate the start of a drag. On the release frame,
`ui.MouseReleasePosition(button)` gives the endpoint before any subsequent pointer motion.

Drag a tab to another dock or into the centre to float it. Drag a floating title bar to reposition the window.
The close button returns the panel to its home dock. Call `Reset()` outside the draw callback to restore defaults.
Use `OverlayCapturesMouse()` to exclude floating windows, modals and their drags from a fixed viewport's input.
Use `WantsMouse()` when all windows should consume pointer input.

When `TakeLayoutChange()` returns true after drawing, persist `SaveLayout()` in the application's settings.
Pass the stored text to `LoadLayout()` during setup. Panel IDs identify saved tabs. The loader skips missing
panels and returns false on malformed data without changing the current layout.

## Styles

Every klvk application loads [`content/kiki/style.json`](../modules/klvk/content/kiki/style.json) from the
executable's content directory during initialisation. That file supplies the complete default style.
The CPU-only library has no file or JSON dependency. A standalone host can call `SetDefaultStyle` or
use the fallback values in [the typed keys](../modules/kiki/code/public/kiki/style.hpp).

Each property resolves independently. A widget's own setting wins, followed by the nearest ancestor,
the context override, the loaded defaults and finally the key's fallback. All children inherit from
their parent. A button override therefore has no effect on its siblings. Use `ui.Get(key)` to read
the effective value during measurement or painting. `ui.Pixels(key)` applies the UI scale to a distance.

```cpp
#include <klvk/kiki/style.hpp>

// After Application::Initialize(), with the Paper override staged by the Markdown example
auto& ui = GetUi();
auto custom = klvk::KikiStyleSchema{}.Load(GetContentDir() / "markdown" / "paper.json");
ui.SetStyleOverride(custom);

auto& button = ui.tree.Get(panel.Add<kiki::Button>("Save"));
kiki::Style highlight;
highlight.Set(kiki::style::Field, {24, 95, 114}).Set(kiki::style::FontSize, 18.f);
button.SetStyleOverride(highlight);
```

Style objects are copy-on-write snapshots. Each setter replaces that layer. To edit it, take a copy
with `StyleOverride()`, call `Set` or `Unset`, then pass it back. `SetStyleOverride({})` clears the
layer. Use `auto scope = ui.WithStyle(highlight);` inside a local block for immediate controls.
The previous style returns when the guard leaves scope. This replaces the old `Context::theme` field.

The [Paper example](../examples/markdown/content/markdown/paper.json) supplies a partial override.
Colour channels are RGB or RGBA integers in the range 0–255. Distances use logical pixels.
`line_height` and the six heading sizes are multipliers. Invalid values, duplicate keys and unknown
names produce an error. Load a replacement first and install it only after successful validation.
Use `KikiStyleMode::Complete` to require every property in the schema.

A widget library can declare its own keys without changing Kiki. Declare a key once. Copies keep its
identity. Values must be copyable and equality comparable. Set the impact to `Paint` if the value
cannot change measurement. The default impact is `Layout`. Changing a layout property on a widget
invalidates its descendants and the path back to the root. A colour-only change preserves measurement
and wrapping caches.

```cpp
inline const kiki::StyleKey<float> MeterWidth{120.f, kiki::StyleImpact::Layout, kiki::style::Positive};
inline const kiki::StyleKey<kiki::Color> MeterFill{{26, 167, 185}, kiki::StyleImpact::Paint};

// Optional JSON bindings in the host
klvk::KikiStyleSchema schema;
schema.Bind("meter.width", MeterWidth);
schema.Bind("meter.fill", MeterFill);
auto style = schema.Parse(R"({"meter":{"width":180,"fill":[45,130,150]}})");
```

For other value types, pass a decoder as the third argument to `Bind`. It receives a
`const nlohmann::json&` and must return an owning value of exactly the key's type. JSON names stay in the host.
The context resolves global styles when they change and checks active local overrides during drawing.

## Markdown

Run `yae run klvk_markdown_example` from a consumer project to try the
[live editor](../examples/markdown/code/private/markdown_example.cpp). Edit the source and watch the
preview update. The windows scroll independently and stack when the framebuffer is narrow. **Paper**
switches the context style. The source editor and selected page button keep their local overrides.
Both pages keep edits in memory until the example exits. Links only switch between these two pages.

```cpp
#include <kiki/markdown.hpp>
#include <kiki/text_area.hpp>

auto& editor = tree.Get(source.Add<kiki::TextArea>("source", "# Controls\n\nPress **Space** to pause."));
auto document = kiki::BuildMarkdown(preview, editor.GetText());
editor.OnChange([&tree, &preview, &document, &editor](std::string_view text)
{
    if (editor.ScrollOffset() <= 0) preview.ScrollToTop();
    tree.Destroy(document.root);
    document = kiki::BuildMarkdown(preview, text);
});
```

Keep the captured objects alive for the callback's lifetime. Create the source window before the
preview to see edits in the same frame. This example rebuilds the preview subtree on each edit.
An application with a block model can retain handles and call `SetRuns` on changed paragraphs.

`TextArea` wraps at the available width, accepts multiline paste and inserts a line break on Enter. Escape restores
the text from the start of the edit.
`SetText` replaces the source programmatically without firing `OnChange`.

For a custom presentation, include [`kiki/markdown_document.hpp`](../modules/kiki/code/public/kiki/markdown_document.hpp)
and call `ParseMarkdown(source)`. The returned blocks own their text, list markers and link targets.
They contain no widget handles or styling decisions. You can inspect them, transform them or pass
the document to `BuildMarkdown`. The builder creates a `Column` with a `RichText` or `Separator`
handle in `document.blocks` for each input block. Consecutive list items share a nested column.
You can change one block with `SetRuns`, `SetFormat` or `SetStyleOverride` and use `RichText` independently
of Markdown. Destroying `document.root` retires the entire subtree.

Pass an optional link callback to `BuildMarkdown` or set `RichText::OnLink`. Kiki passes a target
view valid during the callback. Use bare destinations without whitespace, brackets or parentheses.
The host decides which destinations it accepts.

The parser supports ATX headings, paragraphs, flat ordered and unordered lists, single-line quotes,
horizontal rules, backtick fences, inline code, strong text, emphasis, strikethrough and inline links.
Emphasis uses a colour. HTML execution, images, nested formatting and full CommonMark are outside this subset.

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
        ui.Text(GetLabel());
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

To show a sampled image, construct a `klvk::RegisteredUiTexture` with `GetUiRenderer()` and an
`rhi::Texture`. Pass its `GetId()` and a display size to `ui.Image`. Keep the registration alive through
drawing. The optional `klvk::UiSampler` controls filtering, addressing and border color on both backends.
Use `klvk::TextureChannels::Red` to display single-channel coverage as grayscale.

For interactive inspection, keep a `klvk::TextureViewer viewer{"Atlas"}` and call
`viewer.Draw(*this, texture, "Coverage", nullptr, klvk::TextureChannels::Red)` during `Tick()`.
The viewer tracks the underlying texture identity across moves and replacements.

For a standalone host, provide a `kiki::Font` implementation with `Measure` and attach it with `SetFont`.
Keep it alive while the context uses it. Forward pointer, wheel, keyboard and Unicode character events before
`BeginFrame(framebuffer_size, delta_seconds)`. Submit controls and consume the [draw list](../modules/kiki/code/public/kiki/draw.hpp)
returned by `EndFrame()` before the next frame. Preserve drawing order and apply each command's clip rectangle.
Texture identifiers belong to the renderer that registered them.

## Validation

Use `GetUi().tree.Stats()` to inspect the number of widgets measured and painted in a frame.
`GetUiRenderer().GetQuadCount()` and `GetUiRenderer().GetDrawCallCount()` expose the geometry and batching costs.

Run `yae run kiki_test` for CPU widget and editing checks. Run `yae run klvk_kiki_style_test` from a
consumer project to check the staged style and JSON validation. See the [gallery](kiki-gallery.md)
for interactive checks.
