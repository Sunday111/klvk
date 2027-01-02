#include "kiki/text_area.hpp"

#include "kiki/ui.hpp"
#include "text_edit.hpp"

namespace kiki
{
TextArea::TextArea(std::string_view name, std::string_view text) : Widget(name)
{
    SetText(text);
}
void TextArea::SetText(std::string_view text)
{
    text_ = text;
    std::erase(text_, '\r');
    rows_.clear();
    caret_ = anchor_ = 0;
    trailing_ = false;
    reset_scroll_ = true;
    scroll_ = 0;
    editing_ = false;
    InvalidateLayout();
}
void TextArea::SetHeight(float height)
{
    if (!style::NonNegative(height)) throw std::invalid_argument("Invalid text area height");
    height_ = height;
    InvalidateLayout();
}
Vec2f TextArea::Measure(Context& ui)
{
    rows_.clear();
    return {width_, height_ > 0 ? height_ : ui.LineHeight()};
}

void TextArea::Wrap(Context& ui, float width)
{
    width_ = width;
    rows_.clear();
    const std::string_view text = text_;
    size_t start = 0;
    while (start < text.size())
    {
        float extent = 0;
        size_t i = start, word = start;
        while (i < text.size() && text[i] != '\n')
        {
            auto end = detail::Next(text, i);
            extent += ui.Measure(text.substr(i, end - i)).x();
            if (extent > width && i != start)
            {
                if (word > start) i = word;
                break;
            }
            if (text[i] == ' ' || text[i] == '\t') word = end;
            i = end;
        }
        rows_.push_back({.start = start, .end = i});
        start = i + (i < text.size() && text[i] == '\n' ? 1u : 0u);
    }
    if (text.empty() || text.ends_with('\n')) rows_.push_back({.start = start, .end = start});
}

size_t TextArea::RowIndex(size_t position) const
{
    auto it = std::ranges::upper_bound(rows_, position, {}, &Row::start);
    const auto index = static_cast<size_t>(it - rows_.begin()) - 1;
    if (trailing_ && index && rows_[index - 1].end == position) return index - 1;
    return index;
}
size_t TextArea::Hit(Context& ui, size_t row, float x) const
{
    const auto [start, end] = rows_[row];
    float pen = 0;
    for (size_t i = start; i < end;)
    {
        auto next = detail::Next(text_, i);
        auto advance = ui.Measure(GetText().substr(i, next - i)).x();
        if (pen + advance * .5f > x) return i;
        pen += advance;
        i = next;
    }
    return end;
}
float TextArea::Offset(Context& ui, size_t row, size_t position) const
{
    const auto [start, end] = rows_[row];
    return ui.Measure(GetText().substr(start, std::clamp(position, start, end) - start)).x();
}
bool TextArea::Edit(Context& ui, Vec2f origin)
{
    const auto id = ui.Id("text");
    auto place = [&](size_t row, float x)
    {
        caret_ = Hit(ui, row, x);
        trailing_ = caret_ == rows_[row].end;
    };
    auto hit = [&](Vec2f point)
    {
        auto delta = point - origin;
        auto row = static_cast<size_t>(std::max(0.f, delta.y() / ui.LineHeight()));
        place(std::min(row, rows_.size() - 1), delta.x());
    };
    if (ui.Pressed(id))
    {
        hit(ui.PressPosition());
        if (!ui.KeyDown(Key::LeftShift) && !ui.KeyDown(Key::RightShift)) anchor_ = caret_;
    }
    if (ui.Released(id))
    {
        hit(ui.ReleasePosition());
    }
    else if (ui.Held(id) && ui.MouseDelta() != Vec2f{})
    {
        hit(ui.MousePosition());
    }

    bool changed = false, rewrap = false;
    for (const auto& event : ui.KeyboardEvents())
    {
        const auto key = event.key;
        const bool vertical = key == Key::UpArrow || key == Key::DownArrow;
        if (vertical || key == Key::Home || key == Key::End) navigate_ = true;
        if (vertical || (!event.ctrl && (key == Key::Home || key == Key::End)))
        {
            if (rewrap) Wrap(ui, width_);
            rewrap = false;
            const auto row = RowIndex(caret_);
            if (key == Key::Home)
            {
                caret_ = rows_[row].start;
                trailing_ = false;
            }
            if (key == Key::End)
            {
                caret_ = rows_[row].end;
                trailing_ = true;
            }
            if (key == Key::UpArrow && row > 0) place(row - 1, Offset(ui, row, caret_));
            if (key == Key::DownArrow && row + 1 < rows_.size()) place(row + 1, Offset(ui, row, caret_));
            if (!event.shift) anchor_ = caret_;
            continue;
        }
        const auto before = caret_;
        const bool mutated = detail::ApplyEdit(ui, event, text_, caret_, anchor_, true);
        if (before != caret_ || mutated) trailing_ = false;
        changed |= mutated;
        rewrap |= mutated;
    }
    if (rewrap) Wrap(ui, width_);
    return changed;
}

void TextArea::Paint(Context& ui)
{
    Vec2f size{ui.ItemWidth(), height_ > 0 ? height_ : std::max(0.f, ui.Available().y() - ui.Pixels(style::RowGap))};
    ui.BeginChild(GetLabel(), size);
    const float pad = ui.Pixels(style::LabelPadding);
    const float line = ui.LineHeight();
    float width = std::max(0.f, size.x() - 2 * pad - ui.Scale());
    const auto id = ui.Id("text");
    const Rect bounds{.position = ui.Cursor() + ui.ScrollPosition(), .size = size};
    ui.Fill(bounds, ui.Get(style::Bar));
    ui.Interact(id, bounds);
    const bool reflow = rows_.empty() || !std::equal_to<float>{}(width_, width);
    if (reflow) Wrap(ui, width);
    navigate_ = reflow && caret_visible_;
    bool changed = false;
    auto previous = caret_;
    if (ui.Focused(id))
    {
        if (!editing_ || !ui.WasFocused(id)) original_ = text_;
        ui.TextFocus(true);
        if (ui.KeyPressed(Key::Escape))
        {
            changed = text_ != original_;
            SetText(original_);
            ui.Focus(0);
        }
        else
        {
            changed = Edit(ui, ui.Cursor() + Vec2f{pad, pad});
        }
    }
    editing_ = ui.Focused(id);
    if (rows_.empty()) Wrap(ui, width);
    const float height = static_cast<float>(rows_.size()) * line + 2 * pad;
    const size_t row = RowIndex(caret_);
    float scroll = reset_scroll_ ? 0 : ui.ScrollPosition().y();
    reset_scroll_ = false;
    if (editing_ && (changed || previous != caret_ || navigate_))
    {
        float top = static_cast<float>(row) * line;
        scroll = std::min(top, std::max(scroll, top + line + 2 * pad - size.y()));
    }
    scroll = std::clamp(scroll, 0.f, std::max(0.f, height - size.y()));
    const float caret_y = pad + static_cast<float>(row) * line - scroll;
    caret_visible_ = editing_ && caret_y >= 0 && caret_y + line <= size.y();
    scroll_ = scroll;
    ui.SetScrollPosition({0, scroll});
    const auto origin = ui.Cursor() + Vec2f{pad, pad};
    for (auto i = static_cast<size_t>(scroll / line); i < rows_.size(); ++i)
    {
        auto pos = origin + Vec2f{0, static_cast<float>(i) * line};
        if (pos.y() >= bounds.position.y() + size.y()) break;
        auto [start, end] = rows_[i];
        if (editing_ && anchor_ != caret_)
        {
            float a = Offset(ui, i, std::min(anchor_, caret_));
            float b = Offset(ui, i, std::max(anchor_, caret_));
            if (b > a) ui.Fill({.position = pos + Vec2f{a, 0}, .size = {b - a, line}}, ui.Get(style::Accent));
        }
        ui.DrawText(
            {.position = pos, .size = {width, line}},
            GetText().substr(start, end - start),
            ui.Get(style::Text));
        if (editing_ && i == row)
        {
            ui.Fill(
                {.position = pos + Vec2f{Offset(ui, row, caret_), 0}, .size = {ui.Scale(), line}},
                ui.Get(style::Text));
        }
    }
    ui.Space(height);
    ui.EndChild();
    if (changed && change_)
    {
        auto notify = change_;
        notify(text_);
    }
}
}  // namespace kiki
