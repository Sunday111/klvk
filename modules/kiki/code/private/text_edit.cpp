#include "text_edit.hpp"

#include "kiki/ui.hpp"

namespace kiki::detail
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

bool ApplyEdit(
    Context& ui,
    const KeyboardEvent& event,
    std::string& text,
    size_t& caret,
    size_t& anchor,
    bool multiline)
{
    bool changed = false;
    const bool shift = event.shift;
    const bool ctrl = event.ctrl;
    auto erase = [&]
    {
        auto a = std::min(caret, anchor);
        changed |= anchor != caret;
        text.erase(a, std::max(caret, anchor) - a);
        anchor = caret = a;
    };
    auto move = [&](size_t pos)
    {
        caret = pos;
        if (!shift) anchor = pos;
    };
    if (ctrl && event.key == Key::A)
    {
        anchor = 0;
        caret = text.size();
    }
    if ((!multiline || ctrl) && event.key == Key::Home) move(0);
    if ((!multiline || ctrl) && event.key == Key::End) move(text.size());
    if (event.key == Key::LeftArrow) move(!shift && anchor != caret ? std::min(anchor, caret) : Previous(text, caret));
    if (event.key == Key::RightArrow) move(!shift && anchor != caret ? std::max(anchor, caret) : Next(text, caret));
    if (ctrl && (event.key == Key::C || event.key == Key::X) && anchor != caret)
    {
        const size_t a = std::min(caret, anchor);
        ui.SetClipboard(std::string_view(text).substr(a, std::max(caret, anchor) - a));
        if (event.key == Key::X) erase();
    }
    if (event.key == Key::Backspace)
    {
        if (anchor == caret) anchor = Previous(text, caret);
        erase();
    }
    if (event.key == Key::Delete)
    {
        if (anchor == caret) anchor = Next(text, caret);
        erase();
    }
    auto insert = [&](std::string_view addition)
    {
        if (!multiline) addition = addition.substr(0, addition.find_first_of("\n\r"));
        if (addition.empty()) return;
        erase();
        changed = true;
        text.insert(caret, addition);
        caret += addition.size();
        anchor = caret;
    };
    if (ctrl && event.key == Key::V)
    {
        auto paste = ui.Clipboard();
        if (multiline) std::erase(paste, '\r');
        insert(paste);
    }
    if (multiline && (event.key == Key::Enter || event.key == Key::KeypadEnter)) insert("\n");
    if (event.length && !ctrl) insert(ui.Characters().substr(event.offset, event.length));
    return changed;
}
}  // namespace kiki::detail
