#include "diagnostic_input_player.hpp"

#include <type_traits>

#include "klvk/window.hpp"

namespace klvk
{

DiagnosticInputPlayer::DiagnosticInputPlayer(Window& window, std::optional<edt::Vec2f> initial_cursor_position)
    : window_(window)
{
    if (initial_cursor_position) window_.SeedCursor(initial_cursor_position);
}

void DiagnosticInputPlayer::Finish()
{
    for (size_t index = 0; index != window_.keys_.size(); ++index)
    {
        if (window_.keys_.test(index))
        {
            Apply(KeyInput{.key = static_cast<Key>(index), .action = InputAction::Release});
        }
    }
    for (size_t index = 0; index != window_.mouse_buttons_.size(); ++index)
    {
        if (window_.mouse_buttons_.test(index))
        {
            Apply(MouseButtonInput{.button = static_cast<MouseButton>(index), .action = InputAction::Release});
        }
    }
    window_.ResumeLiveInput();
}

void DiagnosticInputPlayer::Apply(const InputEvent& input)
{
    std::visit(
        [&](const auto& event)
        {
            using Event = std::decay_t<decltype(event)>;
            if constexpr (std::is_same_v<Event, MouseMoveInput>)
            {
                window_.OnMouseMove(event.position);
            }
            else if constexpr (std::is_same_v<Event, MouseButtonInput>)
            {
                window_.OnMouseButton(event.button, event.action);
            }
            else if constexpr (std::is_same_v<Event, MouseScrollInput>)
            {
                window_.OnMouseScroll(event.offset.x(), event.offset.y());
            }
            else if constexpr (std::is_same_v<Event, KeyInput>)
            {
                window_.OnKey(event.key, event.action);
            }
            else if constexpr (std::is_same_v<Event, TextInput>)
            {
                window_.OnTextInput(event.codepoint);
            }
            else if constexpr (std::is_same_v<Event, FocusLostInput>)
            {
                window_.OnFocusLost();
            }
        },
        input);
}

}  // namespace klvk
