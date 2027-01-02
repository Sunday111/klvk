#pragma once
#include <algorithm>
#include <array>
#include <charconv>
#include <cmath>
#include <concepts>
#include <functional>
#include <kiki/draw.hpp>
#include <kiki/input.hpp>
#include <kiki/tree.hpp>
#include <limits>
#include <memory>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
namespace kiki
{
struct ImageRegion
{
    Rect bounds{}, clip{};
    uint64_t window{}, scope{}, owner{};
};
struct WindowOptions
{
    Vec2f position{20, 20}, size{340, 400}, minimum{80, 50};
    // Fixed panes stay below floating windows. Modals always take precedence.
    bool fixed = false, collapsed = false, title = true, autosize = false, save = true;
    // Reapply the supplied placement and collapse state to an existing window.
    bool reset = false;
};
inline std::string_view Visible(std::string_view name)
{
    return name.substr(0, name.find("##"));
}
template <class T>
struct EditResult
{
    T value;
    bool changed = false, began = false, committed = false, cancelled = false;
    bool Apply(T& target) const
    {
        if (changed) target = value;
        return changed;
    }
};
class Context
{
    friend class Tree;
    friend class TextArea;
    friend class DockSpace;
    void DiscardPanelPress();
    [[nodiscard]] uint64_t ControlOwner() const;
    [[nodiscard]] Rect ContentClip() const;
    bool DockTab(std::string_view label, Rect& previous);
    void ForgetDockPanel(
        std::string_view window,
        std::string_view label,
        std::string_view child,
        bool retire,
        std::span<const Rect> keep = {},
        bool hide = false);
    [[nodiscard]] bool WasFocused(uint64_t id) const;
    [[nodiscard]] Vec2f PressPosition() const;
    [[nodiscard]] Vec2f ReleasePosition() const;
    struct State;
    std::unique_ptr<State> s;
    using View = std::string_view;

public:
    Tree tree;
    class StyleScope
    {
        friend class Context;
        friend class Tree;
        Context& ui_;
        Style style_;
        const StyleScope* previous_;
        StyleScope(Context& ui, Style style);

    public:
        StyleScope(const StyleScope&) = delete;
        StyleScope& operator=(const StyleScope&) = delete;
        ~StyleScope();
    };
    void SetDefaultStyle(Style);
    void SetStyleOverride(Style);
    [[nodiscard]] Style DefaultStyle() const { return defaults_; }
    [[nodiscard]] Style StyleOverride() const { return overrides_; }
    [[nodiscard]] StyleScope WithStyle(Style style) { return {*this, std::move(style)}; }
    template <class T>
    [[nodiscard]] T Get(const StyleKey<T>& key) const
    {
        for (auto* p = scope_; p; p = p->previous_)
        {
            if (auto* local = p->style_.Find(key)) return *local;
        }
        if (key.id_ < values_.size())
        {
            if (auto* value = std::any_cast<T>(&values_[key.id_])) return *value;
        }
        return key.fallback_;
    }
    [[nodiscard]] float Pixels(const StyleKey<float>& key) const { return Get(key) * Scale(); }

    Context();
    ~Context();
    void SetFont(Font&);
    void BeginFrame(Vec2f, float);
    const DrawList& EndFrame();
    void Move(Vec2f);
    void SeedCursor(Vec2f);
    void Mouse(ButtonId, bool);
    void Wheel(Vec2f);
    void Keyboard(Key, bool);
    void Character(char32_t);
    void LoseFocus();
    void SetClipboardHandlers(std::function<void(View)>, std::function<std::string()>);
    void SetClipboard(View);
    std::string Clipboard();
    [[nodiscard]] std::string SaveSettings() const;
    void LoadSettings(View);
    void Overlay(View);
    bool BeginWindow(View, WindowOptions = {}, bool* open = nullptr);
    void EndWindow();
    void Text(View);
    void Text(View, Color);
    // Wrap at spaces and tabs, splitting long runs only between UTF-8 code points.
    void WrappedText(View);
    void Separator();
    void SameLine();
    void Space(float);
    void SetNextWidth(float);
    void PushId(uint64_t);
    void PushId(View);
    void PopId();
    void BeginDisabled(bool = true);
    void EndDisabled();
    bool Button(View);
    bool Selectable(View, bool);
    bool Radio(View, bool);
    bool Header(View, bool = false);
    bool TreeNode(View);
    void TreePop();
    EditResult<bool> Checkbox(View, bool);
    template <class T>
    EditResult<T> Combo(View label, T current, std::span<const std::pair<View, T>> choices)
    {
        EditResult<T> result{current};
        View selected;
        for (auto& [name, value] : choices)
        {
            if (value == current) selected = name;
        }
        PushId(label);
        auto& title = combo_title_;
        title = Visible(label);
        title += " : ";
        title += selected;
        title += "###combo";
        const auto header_id = Id(title);
        if (Header(title))
        {
            size_t index = 0;
            for (auto& [name, value] : choices)
            {
                PushId(++index);
                if (Selectable(name, current == value))
                {
                    result = {value, current != value, true, true, false};
                    Collapse(header_id);
                }
                PopId();
            }
        }
        PopId();
        return result;
    }
    void Collapse(uint64_t);
    void Progress(float, View);
    void OpenModal(View);
    bool BeginModal(View);
    void CloseModal();
    void EndModal();
    [[nodiscard]] bool HasModal() const;
    [[nodiscard]] bool WantsMouse() const;
    // Floating and modal windows block the workspace beneath them, including drags begun over them.
    [[nodiscard]] bool OverlayCapturesMouse() const;
    [[nodiscard]] bool WantsKeyboard() const;
    [[nodiscard]] bool WantsText() const;
    [[nodiscard]] bool IsActive() const;
    [[nodiscard]] Vec2f MousePosition() const;
    [[nodiscard]] Vec2f MouseDelta() const;
    [[nodiscard]] Vec2f Scroll() const;
    [[nodiscard]] bool MouseDown(ButtonId) const;
    [[nodiscard]] bool MouseClicked(ButtonId) const;
    [[nodiscard]] bool MouseDoubleClicked(ButtonId) const;
    [[nodiscard]] bool KeyDown(Key) const;
    [[nodiscard]] bool KeyPressed(Key) const;
    [[nodiscard]] Vec2f Size() const;
    [[nodiscard]] Vec2f WindowPosition() const;
    [[nodiscard]] Vec2f WindowSize() const;
    [[nodiscard]] Vec2f Available() const;
    [[nodiscard]] Vec2f Measure(View) const;
    [[nodiscard]] float LineHeight() const;
    [[nodiscard]] float Scale() const;
    void SetScale(float);
    void PushFontScale(float);
    void PopFontScale();
    void BeginTable(std::span<const float>);
    void NextColumn();
    void EndTable();
    [[nodiscard]] Vec2f MousePressPosition(ButtonId) const;
    [[nodiscard]] std::optional<Vec2f> MouseReleasePosition(ButtonId) const;
    // Query after drawing all windows so a newly opened panel blocks the image immediately.
    [[nodiscard]] bool ImagePressed(const ImageRegion&, ButtonId button = ButtonId::Left) const;
    [[nodiscard]] bool ImageContains(const ImageRegion&, Vec2f point) const;
    ImageRegion Image(TextureId, Vec2f, Vec2f = {0, 0}, Vec2f = {1, 1});
    [[nodiscard]] bool Hovered() const;
    [[nodiscard]] Vec2f Cursor() const;
    void BeginChild(View, Vec2f);
    void EndChild();
    [[nodiscard]] Vec2f ScrollPosition() const;
    void SetScrollPosition(Vec2f);
    [[nodiscard]] uint64_t Id(View) const;
    Rect Item(View);
    [[nodiscard]] float ItemWidth() const;
    Rect Reserve(float height);
    bool Interact(uint64_t, Rect);
    bool InteractRegions(uint64_t, std::span<const Rect>);
    [[nodiscard]] bool Held(uint64_t) const;
    [[nodiscard]] uint64_t FocusedId() const;
    [[nodiscard]] bool Focused(uint64_t) const;
    [[nodiscard]] bool Pressed(uint64_t) const;
    [[nodiscard]] bool Released(uint64_t) const;
    void Focus(uint64_t);
    void TextFocus(bool);
    void Fill(Rect, Color);
    void Line(Vec2f start, Vec2f end, Color color, float width = 1.f);
    void Border(Rect bounds, Color color, float width = 1.f);
    void Label(Rect, View, Color);
    void Label(Rect r, View text) { Label(r, text, Get(style::Text)); }
    void DrawText(Rect, View, Color);
    // Ordered key presses and text for this frame. Both views expire at the next BeginFrame.
    [[nodiscard]] std::span<const KeyboardEvent> KeyboardEvents() const;
    [[nodiscard]] View Characters() const;
#include "edit.inl"
private:
    Style defaults_, overrides_;
    const StyleScope* scope_{};
    std::vector<std::any> values_;
    void SetStyles(Style defaults, Style overrides);
    [[nodiscard]] float PixelSize() const;
    [[nodiscard]] float ItemHeight() const;
    float ConstrainWidth(float width);
    void RestoreWidth(float limit);
    std::string combo_title_;
    Rect Place(Vec2f);
    void Emit(Rect, Color, View = {}, TextureId = {}, Vec2f = {0, 0}, Vec2f = {1, 1});
};
}  // namespace kiki
