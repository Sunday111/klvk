#include "input_mapping.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <algorithm>
#include <array>

namespace klvk
{
namespace
{

struct KeyMapping
{
    std::string_view name;
    Key key;
    int glfw_key;
};

constexpr auto kKeyMappings = std::to_array<KeyMapping>({
    {"tab", Key::Tab, GLFW_KEY_TAB},
    {"left", Key::LeftArrow, GLFW_KEY_LEFT},
    {"right", Key::RightArrow, GLFW_KEY_RIGHT},
    {"up", Key::UpArrow, GLFW_KEY_UP},
    {"down", Key::DownArrow, GLFW_KEY_DOWN},
    {"page_up", Key::PageUp, GLFW_KEY_PAGE_UP},
    {"page_down", Key::PageDown, GLFW_KEY_PAGE_DOWN},
    {"home", Key::Home, GLFW_KEY_HOME},
    {"end", Key::End, GLFW_KEY_END},
    {"insert", Key::Insert, GLFW_KEY_INSERT},
    {"delete", Key::Delete, GLFW_KEY_DELETE},
    {"backspace", Key::Backspace, GLFW_KEY_BACKSPACE},
    {"space", Key::Space, GLFW_KEY_SPACE},
    {"enter", Key::Enter, GLFW_KEY_ENTER},
    {"escape", Key::Escape, GLFW_KEY_ESCAPE},
    {"apostrophe", Key::Apostrophe, GLFW_KEY_APOSTROPHE},
    {"comma", Key::Comma, GLFW_KEY_COMMA},
    {"minus", Key::Minus, GLFW_KEY_MINUS},
    {"period", Key::Period, GLFW_KEY_PERIOD},
    {"slash", Key::Slash, GLFW_KEY_SLASH},
    {"semicolon", Key::Semicolon, GLFW_KEY_SEMICOLON},
    {"equal", Key::Equal, GLFW_KEY_EQUAL},
    {"left_bracket", Key::LeftBracket, GLFW_KEY_LEFT_BRACKET},
    {"backslash", Key::Backslash, GLFW_KEY_BACKSLASH},
    {"right_bracket", Key::RightBracket, GLFW_KEY_RIGHT_BRACKET},
    {"grave_accent", Key::GraveAccent, GLFW_KEY_GRAVE_ACCENT},
    {"caps_lock", Key::CapsLock, GLFW_KEY_CAPS_LOCK},
    {"scroll_lock", Key::ScrollLock, GLFW_KEY_SCROLL_LOCK},
    {"num_lock", Key::NumLock, GLFW_KEY_NUM_LOCK},
    {"print_screen", Key::PrintScreen, GLFW_KEY_PRINT_SCREEN},
    {"pause", Key::Pause, GLFW_KEY_PAUSE},
    {"0", Key::Num0, GLFW_KEY_0},
    {"1", Key::Num1, GLFW_KEY_1},
    {"2", Key::Num2, GLFW_KEY_2},
    {"3", Key::Num3, GLFW_KEY_3},
    {"4", Key::Num4, GLFW_KEY_4},
    {"5", Key::Num5, GLFW_KEY_5},
    {"6", Key::Num6, GLFW_KEY_6},
    {"7", Key::Num7, GLFW_KEY_7},
    {"8", Key::Num8, GLFW_KEY_8},
    {"9", Key::Num9, GLFW_KEY_9},
    {"a", Key::A, GLFW_KEY_A},
    {"b", Key::B, GLFW_KEY_B},
    {"c", Key::C, GLFW_KEY_C},
    {"d", Key::D, GLFW_KEY_D},
    {"e", Key::E, GLFW_KEY_E},
    {"f", Key::F, GLFW_KEY_F},
    {"g", Key::G, GLFW_KEY_G},
    {"h", Key::H, GLFW_KEY_H},
    {"i", Key::I, GLFW_KEY_I},
    {"j", Key::J, GLFW_KEY_J},
    {"k", Key::K, GLFW_KEY_K},
    {"l", Key::L, GLFW_KEY_L},
    {"m", Key::M, GLFW_KEY_M},
    {"n", Key::N, GLFW_KEY_N},
    {"o", Key::O, GLFW_KEY_O},
    {"p", Key::P, GLFW_KEY_P},
    {"q", Key::Q, GLFW_KEY_Q},
    {"r", Key::R, GLFW_KEY_R},
    {"s", Key::S, GLFW_KEY_S},
    {"t", Key::T, GLFW_KEY_T},
    {"u", Key::U, GLFW_KEY_U},
    {"v", Key::V, GLFW_KEY_V},
    {"w", Key::W, GLFW_KEY_W},
    {"x", Key::X, GLFW_KEY_X},
    {"y", Key::Y, GLFW_KEY_Y},
    {"z", Key::Z, GLFW_KEY_Z},
    {"f1", Key::F1, GLFW_KEY_F1},
    {"f2", Key::F2, GLFW_KEY_F2},
    {"f3", Key::F3, GLFW_KEY_F3},
    {"f4", Key::F4, GLFW_KEY_F4},
    {"f5", Key::F5, GLFW_KEY_F5},
    {"f6", Key::F6, GLFW_KEY_F6},
    {"f7", Key::F7, GLFW_KEY_F7},
    {"f8", Key::F8, GLFW_KEY_F8},
    {"f9", Key::F9, GLFW_KEY_F9},
    {"f10", Key::F10, GLFW_KEY_F10},
    {"f11", Key::F11, GLFW_KEY_F11},
    {"f12", Key::F12, GLFW_KEY_F12},
    {"keypad_0", Key::Keypad0, GLFW_KEY_KP_0},
    {"keypad_1", Key::Keypad1, GLFW_KEY_KP_1},
    {"keypad_2", Key::Keypad2, GLFW_KEY_KP_2},
    {"keypad_3", Key::Keypad3, GLFW_KEY_KP_3},
    {"keypad_4", Key::Keypad4, GLFW_KEY_KP_4},
    {"keypad_5", Key::Keypad5, GLFW_KEY_KP_5},
    {"keypad_6", Key::Keypad6, GLFW_KEY_KP_6},
    {"keypad_7", Key::Keypad7, GLFW_KEY_KP_7},
    {"keypad_8", Key::Keypad8, GLFW_KEY_KP_8},
    {"keypad_9", Key::Keypad9, GLFW_KEY_KP_9},
    {"keypad_decimal", Key::KeypadDecimal, GLFW_KEY_KP_DECIMAL},
    {"keypad_divide", Key::KeypadDivide, GLFW_KEY_KP_DIVIDE},
    {"keypad_multiply", Key::KeypadMultiply, GLFW_KEY_KP_MULTIPLY},
    {"keypad_subtract", Key::KeypadSubtract, GLFW_KEY_KP_SUBTRACT},
    {"keypad_add", Key::KeypadAdd, GLFW_KEY_KP_ADD},
    {"keypad_enter", Key::KeypadEnter, GLFW_KEY_KP_ENTER},
    {"keypad_equal", Key::KeypadEqual, GLFW_KEY_KP_EQUAL},
    {"left_shift", Key::LeftShift, GLFW_KEY_LEFT_SHIFT},
    {"left_ctrl", Key::LeftCtrl, GLFW_KEY_LEFT_CONTROL},
    {"left_alt", Key::LeftAlt, GLFW_KEY_LEFT_ALT},
    {"left_super", Key::LeftSuper, GLFW_KEY_LEFT_SUPER},
    {"right_shift", Key::RightShift, GLFW_KEY_RIGHT_SHIFT},
    {"right_ctrl", Key::RightCtrl, GLFW_KEY_RIGHT_CONTROL},
    {"right_alt", Key::RightAlt, GLFW_KEY_RIGHT_ALT},
    {"right_super", Key::RightSuper, GLFW_KEY_RIGHT_SUPER},
    {"menu", Key::Menu, GLFW_KEY_MENU},
});

const KeyMapping* FindKey(Key key) noexcept
{
    const auto found = std::ranges::find(kKeyMappings, key, &KeyMapping::key);
    return found == std::ranges::end(kKeyMappings) ? nullptr : found;
}

}  // namespace

std::optional<Key> KeyFromName(std::string_view name) noexcept
{
    const auto found = std::ranges::find(kKeyMappings, name, &KeyMapping::name);
    if (found == std::ranges::end(kKeyMappings)) return std::nullopt;
    return found->key;
}

std::optional<std::string_view> KeyToName(Key key) noexcept
{
    const KeyMapping* found = FindKey(key);
    if (found == nullptr) return std::nullopt;
    return found->name;
}

std::optional<Key> KeyFromGlfw(int glfw_key) noexcept
{
    const auto found = std::ranges::find(kKeyMappings, glfw_key, &KeyMapping::glfw_key);
    if (found == std::ranges::end(kKeyMappings)) return std::nullopt;
    return found->key;
}

std::optional<MouseButton> MouseButtonFromGlfw(int glfw_button) noexcept
{
    switch (glfw_button)
    {
    case GLFW_MOUSE_BUTTON_LEFT:
        return MouseButton::Left;
    case GLFW_MOUSE_BUTTON_RIGHT:
        return MouseButton::Right;
    case GLFW_MOUSE_BUTTON_MIDDLE:
        return MouseButton::Middle;
    case GLFW_MOUSE_BUTTON_4:
        return MouseButton::Button4;
    case GLFW_MOUSE_BUTTON_5:
        return MouseButton::Button5;
    default:
        return std::nullopt;
    }
}

}  // namespace klvk
