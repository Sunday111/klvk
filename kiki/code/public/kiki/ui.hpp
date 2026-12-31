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
#include <span>
#include <string>
#include <string_view>
#include <type_traits>
namespace kiki
{
struct WindowOptions
{
    Vec2f position{20, 20}, size{340, 400}, minimum{80, 50};
    bool fixed = false, collapsed = false, title = true, autosize = false, save = true;
};
struct Theme
{
    Color panel{32, 35, 43, 250}, bar{41, 46, 57}, field{49, 55, 67}, hover{65, 75, 91}, accent{37, 108, 147},
        text{230, 233, 240};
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
    struct State;
    std::unique_ptr<State> s;
    using View = std::string_view;

public:
    Tree tree;
    Theme theme;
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
    std::string SaveSettings() const;
    void LoadSettings(View);
    void Overlay(View);
    bool BeginWindow(View, WindowOptions = {}, bool* open = nullptr);
    void EndWindow();
    void Text(View);
    void Text(View, Color);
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
            if (value == current) selected = name;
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
    bool HasModal() const;
    bool WantsMouse() const;
    bool WantsKeyboard() const;
    bool WantsText() const;
    bool IsActive() const;
    Vec2f MousePosition() const;
    Vec2f MouseDelta() const;
    Vec2f Scroll() const;
    bool MouseDown(ButtonId) const;
    bool MouseClicked(ButtonId) const;
    bool MouseDoubleClicked(ButtonId) const;
    bool KeyDown(Key) const;
    bool KeyPressed(Key) const;
    Vec2f Size() const;
    Vec2f WindowPosition() const;
    Vec2f WindowSize() const;
    Vec2f Available() const;
    Vec2f Measure(View) const;
    float LineHeight() const;
    float Scale() const;
    void SetScale(float);
    void PushFontScale(float);
    void PopFontScale();
    void BeginTable(std::span<const float>);
    void NextColumn();
    void EndTable();
    void Image(TextureId, Vec2f, Vec2f = {0, 0}, Vec2f = {1, 1});
    bool Hovered() const;
    Vec2f Cursor() const;
    void BeginChild(View, Vec2f);
    void EndChild();
    Vec2f ScrollPosition() const;
    void SetScrollPosition(Vec2f);
    uint64_t Id(View) const;
    Rect Item(View);
    bool Interact(uint64_t, Rect);
    bool Held(uint64_t) const;
    bool Focused(uint64_t) const;
    bool Pressed(uint64_t) const;
    bool Released(uint64_t) const;
    void Focus(uint64_t);
    void TextFocus(bool);
    void Fill(Rect, Color);
    void Line(Vec2f start, Vec2f end, Color color, float width = 1.f);
    void Border(Rect bounds, Color color, float width = 1.f);
    void Label(Rect, View, Color = {230, 233, 240});
    View Characters() const;
#include "edit.inl"
private:
    std::string combo_title_;
    Rect Place(Vec2f);
    void Emit(Rect, Color, View = {}, TextureId = {}, Vec2f = {0, 0}, Vec2f = {1, 1});
};
}  // namespace kiki
