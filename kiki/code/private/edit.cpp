#include <kiki/ui.hpp>

namespace kiki
{
namespace
{
bool Continuation(char c)
{
    return (static_cast<unsigned char>(c) & 0xc0) == 0x80;
}
size_t Previous(std::string_view text, size_t i)
{
    if (i) --i;
    while (i && Continuation(text[i])) --i;
    return i;
}
size_t Next(std::string_view text, size_t i)
{
    if (i < text.size()) ++i;
    while (i < text.size() && Continuation(text[i])) ++i;
    return i;
}
}  // namespace

long double
Context::SliderPosition(long double input, long double low, long double high, bool logarithmic, bool inverse)
{
    if (!(low < high)) return inverse ? low : 0;
    const bool positive = low > 0;
    auto project = [=](long double x)
    {
        if (!logarithmic) return x;
        return positive ? std::log(x) : std::asinh(x);
    };
    const long double a = project(low), b = project(high);
    if (!inverse)
    {
        if (!(input > low)) return 0;
        if (input >= high) return 1;
        if (!(b > a)) return (input - low) / (high - low);
        return std::clamp((project(input) - a) / (b - a), 0.L, 1.L);
    }
    if (input <= 0) return low;
    if (input >= 1) return high;
    if (!(b > a)) return std::lerp(low, high, input);
    const long double x = std::lerp(a, b, input);
    if (!logarithmic) return x;
    return positive ? std::exp(x) : std::sinh(x);
}

void Context::EndEditingFrame()
{
    if (!editor_.seen) editor_.id = 0;
    editor_.seen = false;
    closing_editor_.id = 0;
}

void Context::CancelEditing()
{
    editor_.cancelled = true;
}

void Context::StartEdit(uint64_t id, View text, bool typing)
{
    if (editor_.id && editor_.id != id) std::swap(editor_, closing_editor_);
    editor_.original = text;
    editor_.buffer = text;
    editor_.id = id;
    editor_.typing = typing;
    editor_.anchor = editor_.first = 0;
    editor_.caret = text.size();
    editor_.start_x = MousePosition().x();
    editor_.cancelled = false;
    editor_.seen = true;
    Focus(id);
}

Rect Context::DrawEditBackground(uint64_t id, Rect bounds, View label, float fraction)
{
    Fill(bounds, Hovered() ? theme.hover : theme.field);
    if (fraction > 0)
    {
        Rect bar = bounds;
        bar.size.x() *= fraction;
        Fill(bar, theme.accent);
    }
    if (Focused(id))
    {
        Rect underline = bounds;
        underline.size.y() = 2.f * Scale();
        underline.position.y() += bounds.size.y() - underline.size.y();
        Fill(underline, theme.text);
    }
    const auto title = Visible(label);
    if (!title.empty())
    {
        Rect area = bounds;
        area.size.x() = std::min(bounds.size.x() * .62f, Measure(title).x() + 15 * Scale());
        Label(area, title, theme.text);
        bounds.position.x() += area.size.x();
        bounds.size.x() -= area.size.x();
    }
    return bounds;
}

void Context::EditString(EditorState& state, Rect bounds, bool started)
{
    TextFocus(true);
    auto& text = state.buffer;
    auto& caret = state.caret;
    auto& anchor = state.anchor;
    const bool shift = KeyDown(Key::LeftShift) || KeyDown(Key::RightShift);
    const bool ctrl = KeyDown(Key::LeftCtrl) || KeyDown(Key::RightCtrl);
    if (!started && (Pressed(state.id) || (Held(state.id) && std::abs(MouseDelta().x()) > 0)))
    {
        const float x = MousePosition().x() - bounds.position.x() - Scale() * 5;
        caret = state.first;
        float pen = 0;
        while (caret < text.size())
        {
            const size_t end = Next(text, caret);
            const float width = Measure(View(text).substr(caret, end - caret)).x();
            if (pen + width * .5f > x) break;
            pen += width;
            caret = end;
        }
        if (Pressed(state.id) && !shift) anchor = caret;
    }
    auto erase = [&]
    {
        auto a = std::min(caret, anchor);
        text.erase(a, std::max(caret, anchor) - a);
        anchor = caret = a;
    };
    auto move = [&](size_t pos)
    {
        caret = pos;
        if (!shift) anchor = pos;
    };
    if (ctrl && KeyPressed(Key::A))
    {
        anchor = 0;
        caret = text.size();
    }
    if (KeyPressed(Key::Home)) move(0);
    if (KeyPressed(Key::End)) move(text.size());
    if (KeyPressed(Key::LeftArrow)) move(!shift && anchor != caret ? std::min(anchor, caret) : Previous(text, caret));
    if (KeyPressed(Key::RightArrow)) move(!shift && anchor != caret ? std::max(anchor, caret) : Next(text, caret));
    if (ctrl && (KeyPressed(Key::C) || KeyPressed(Key::X)) && anchor != caret)
    {
        const size_t a = std::min(caret, anchor);
        SetClipboard(View(text).substr(a, std::max(caret, anchor) - a));
        if (KeyPressed(Key::X)) erase();
    }
    if (KeyPressed(Key::Backspace))
    {
        if (anchor == caret) anchor = Previous(text, caret);
        erase();
    }
    if (KeyPressed(Key::Delete))
    {
        if (anchor == caret) anchor = Next(text, caret);
        erase();
    }
    auto insert = [&](View addition)
    {
        addition = addition.substr(0, addition.find_first_of("\n\r"));
        if (addition.empty()) return;
        erase();
        text.insert(caret, addition);
        caret += addition.size();
        anchor = caret;
    };
    if (ctrl && KeyPressed(Key::V)) insert(Clipboard());
    if (!ctrl) insert(Characters());
}

void Context::DrawBuffer(EditorState& state, Rect bounds, bool valid)
{
    const View text = state.buffer;
    const float width = std::max(0.f, bounds.size.x() - Scale() * 12);
    auto& first = state.first;
    first = state.caret;
    float cursor = 0;
    while (first)
    {
        auto i = Previous(text, first);
        float advance = Measure(text.substr(i, first - i)).x();
        if (cursor + advance > width) break;
        first = i;
        cursor += advance;
    }
    const float left = bounds.position.x() + Scale() * 5;
    if (state.anchor != state.caret)
    {
        const size_t edge = std::max(first, state.anchor);
        const float x = std::min(width, Measure(text.substr(first, edge - first)).x());
        Fill(
            {{left + std::min(cursor, x), bounds.position.y()}, {std::abs(x - cursor), bounds.size.y()}},
            theme.accent);
    }
    Label(bounds, text.substr(first), valid ? theme.text : Color{255, 122, 110});
    Fill({{left + cursor, bounds.position.y() + Scale() * 3}, {Scale(), bounds.size.y() - Scale() * 6}}, theme.text);
}

EditResult<std::string> Context::InputText(View label, View value)
{
    EditResult<std::string> result{std::string(value)};
    const auto id = Id(label);
    const Rect bounds = Item(label);
    Interact(id, bounds);
    if (editor_.id != id && Focused(id))
    {
        StartEdit(id, value, true);
        result.began = true;
    }
    Rect field = DrawEditBackground(id, bounds, label, 0);
    EditorState* state = editor_.id == id ? &editor_ : closing_editor_.id == id ? &closing_editor_ : nullptr;
    if (state)
    {
        state->seen = true;
        result.cancelled = state->cancelled || (Focused(id) && KeyPressed(Key::Escape));
        if (Focused(id) && !result.cancelled) EditString(*state, field, result.began);
        result.committed =
            !result.cancelled && (!Focused(id) || KeyPressed(Key::Enter) || KeyPressed(Key::KeypadEnter));
        result.value = result.cancelled ? state->original : state->buffer;
        result.changed = result.value != value;
        if (result.committed || result.cancelled)
        {
            state->id = 0;
            if (Focused(id)) Focus(0);
        }
        else
        {
            DrawBuffer(*state, field, true);
            return result;
        }
    }
    Label(field, result.value, theme.text);
    return result;
}

EditResult<edt::Vec3f> Context::ColorEdit(View label, edt::Vec3f value)
{
    EditResult<edt::Vec3f> result{value};
    PushId(label);
    if (!Visible(label).empty()) Text(Visible(label));
    constexpr std::array weights{1.f, 1.f, 1.f};
    constexpr std::array names{"R", "G", "B"};
    BeginTable(weights);
    for (size_t i = 0; i < 3; ++i)
    {
        if (i) NextColumn();
        const auto channel = Slider(names[i], value.data()[i], 0.f, 1.f);
        result.value.data()[i] = channel.value;
        result.changed |= channel.changed;
        result.began |= channel.began;
        result.committed |= channel.committed;
        result.cancelled |= channel.cancelled;
    }
    EndTable();
    PopId();
    return result;
}
}  // namespace kiki
