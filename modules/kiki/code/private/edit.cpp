#include <kiki/ui.hpp>

#include "text_edit.hpp"

namespace kiki
{
Context::SliderScalar
Context::SliderPosition(SliderScalar input, SliderScalar low, SliderScalar high, bool logarithmic, bool inverse)
{
    if (!(low < high)) return inverse ? low : 0;
    const bool positive = low > 0;
    auto project = [=](SliderScalar x)
    {
        if (!logarithmic) return x;
        return positive ? std::log(x) : std::asinh(x);
    };
    const SliderScalar a = project(low), b = project(high);
    if (!inverse)
    {
        if (!(input > low)) return 0;
        if (input >= high) return 1;
        if (!(b > a)) return (input - low) / (high - low);
        return std::clamp((project(input) - a) / (b - a), SliderScalar{0}, SliderScalar{1});
    }
    if (input <= 0) return low;
    if (input >= 1) return high;
    if (!(b > a)) return std::lerp(low, high, input);
    const SliderScalar x = std::lerp(a, b, input);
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
    editor_.owner = ControlOwner();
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
    Fill(bounds, Hovered() ? Get(style::Hover) : Get(style::Field));
    if (fraction > 0)
    {
        Rect bar = bounds;
        bar.size.x() *= fraction;
        Fill(bar, Get(style::Accent));
    }
    if (Focused(id))
    {
        Rect underline = bounds;
        underline.size.y() = Pixels(style::FocusThickness);
        underline.position.y() += bounds.size.y() - underline.size.y();
        Fill(underline, Get(style::Text));
    }
    const auto title = Visible(label);
    if (!title.empty())
    {
        Rect area = bounds;
        area.size.x() = std::min(
            bounds.size.x() * Get(style::FieldLabelFraction),
            Measure(title).x() + std::max(Pixels(style::FieldLabelPadding), Pixels(style::LabelPadding)));
        Label(area, title, Get(style::Text));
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
    if (!started && (Pressed(state.id) || (Held(state.id) && std::abs(MouseDelta().x()) > 0)))
    {
        const float x = MousePosition().x() - bounds.position.x() - Pixels(style::LabelPadding);
        caret = state.first;
        float pen = 0;
        while (caret < text.size())
        {
            const size_t end = detail::Next(text, caret);
            const float width = Measure(View(text).substr(caret, end - caret)).x();
            if (pen + width * .5f > x) break;
            pen += width;
            caret = end;
        }
        if (Pressed(state.id) && !shift) anchor = caret;
    }
    for (const auto& event : KeyboardEvents()) detail::ApplyEdit(*this, event, text, caret, anchor, false);
}

void Context::DrawBuffer(EditorState& state, Rect bounds, bool valid)
{
    const View text = state.buffer;
    const float width = std::max(0.f, bounds.size.x() - 2 * (Pixels(style::LabelPadding) + Scale()));
    auto& first = state.first;
    first = state.caret;
    float cursor = 0;
    while (first)
    {
        auto i = detail::Previous(text, first);
        float advance = Measure(text.substr(i, first - i)).x();
        if (cursor + advance > width) break;
        first = i;
        cursor += advance;
    }
    const float left = bounds.position.x() + Pixels(style::LabelPadding);
    if (state.anchor != state.caret)
    {
        const size_t edge = std::max(first, state.anchor);
        const float x = std::min(width, Measure(text.substr(first, edge - first)).x());
        Fill(
            {.position = {left + std::min(cursor, x), bounds.position.y()},
             .size = {std::abs(x - cursor), bounds.size.y()}},
            Get(style::Accent));
    }
    Label(bounds, text.substr(first), valid ? Get(style::Text) : Get(style::Invalid));
    Fill(
        {.position = {left + cursor, bounds.position.y() + Scale() * 3},
         .size = {Scale(), bounds.size.y() - Scale() * 6}},
        Get(style::Text));
}

EditResult<std::string> Context::InputText(View label, View value)
{
    EditResult<std::string> result{.value = std::string(value)};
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
    Label(field, result.value, Get(style::Text));
    return result;
}

EditResult<edt::Vec3f> Context::ColorEdit(View label, edt::Vec3f value)
{
    EditResult<edt::Vec3f> result{.value = value};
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
