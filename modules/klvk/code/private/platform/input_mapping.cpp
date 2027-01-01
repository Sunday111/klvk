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
    {.name = "tab", .key = Key::Tab, .glfw_key = GLFW_KEY_TAB},
    {.name = "left", .key = Key::LeftArrow, .glfw_key = GLFW_KEY_LEFT},
    {.name = "right", .key = Key::RightArrow, .glfw_key = GLFW_KEY_RIGHT},
    {.name = "up", .key = Key::UpArrow, .glfw_key = GLFW_KEY_UP},
    {.name = "down", .key = Key::DownArrow, .glfw_key = GLFW_KEY_DOWN},
    {.name = "page_up", .key = Key::PageUp, .glfw_key = GLFW_KEY_PAGE_UP},
    {.name = "page_down", .key = Key::PageDown, .glfw_key = GLFW_KEY_PAGE_DOWN},
    {.name = "home", .key = Key::Home, .glfw_key = GLFW_KEY_HOME},
    {.name = "end", .key = Key::End, .glfw_key = GLFW_KEY_END},
    {.name = "insert", .key = Key::Insert, .glfw_key = GLFW_KEY_INSERT},
    {.name = "delete", .key = Key::Delete, .glfw_key = GLFW_KEY_DELETE},
    {.name = "backspace", .key = Key::Backspace, .glfw_key = GLFW_KEY_BACKSPACE},
    {.name = "space", .key = Key::Space, .glfw_key = GLFW_KEY_SPACE},
    {.name = "enter", .key = Key::Enter, .glfw_key = GLFW_KEY_ENTER},
    {.name = "escape", .key = Key::Escape, .glfw_key = GLFW_KEY_ESCAPE},
    {.name = "apostrophe", .key = Key::Apostrophe, .glfw_key = GLFW_KEY_APOSTROPHE},
    {.name = "comma", .key = Key::Comma, .glfw_key = GLFW_KEY_COMMA},
    {.name = "minus", .key = Key::Minus, .glfw_key = GLFW_KEY_MINUS},
    {.name = "period", .key = Key::Period, .glfw_key = GLFW_KEY_PERIOD},
    {.name = "slash", .key = Key::Slash, .glfw_key = GLFW_KEY_SLASH},
    {.name = "semicolon", .key = Key::Semicolon, .glfw_key = GLFW_KEY_SEMICOLON},
    {.name = "equal", .key = Key::Equal, .glfw_key = GLFW_KEY_EQUAL},
    {.name = "left_bracket", .key = Key::LeftBracket, .glfw_key = GLFW_KEY_LEFT_BRACKET},
    {.name = "backslash", .key = Key::Backslash, .glfw_key = GLFW_KEY_BACKSLASH},
    {.name = "right_bracket", .key = Key::RightBracket, .glfw_key = GLFW_KEY_RIGHT_BRACKET},
    {.name = "grave_accent", .key = Key::GraveAccent, .glfw_key = GLFW_KEY_GRAVE_ACCENT},
    {.name = "caps_lock", .key = Key::CapsLock, .glfw_key = GLFW_KEY_CAPS_LOCK},
    {.name = "scroll_lock", .key = Key::ScrollLock, .glfw_key = GLFW_KEY_SCROLL_LOCK},
    {.name = "num_lock", .key = Key::NumLock, .glfw_key = GLFW_KEY_NUM_LOCK},
    {.name = "print_screen", .key = Key::PrintScreen, .glfw_key = GLFW_KEY_PRINT_SCREEN},
    {.name = "pause", .key = Key::Pause, .glfw_key = GLFW_KEY_PAUSE},
    {.name = "0", .key = Key::Num0, .glfw_key = GLFW_KEY_0},
    {.name = "1", .key = Key::Num1, .glfw_key = GLFW_KEY_1},
    {.name = "2", .key = Key::Num2, .glfw_key = GLFW_KEY_2},
    {.name = "3", .key = Key::Num3, .glfw_key = GLFW_KEY_3},
    {.name = "4", .key = Key::Num4, .glfw_key = GLFW_KEY_4},
    {.name = "5", .key = Key::Num5, .glfw_key = GLFW_KEY_5},
    {.name = "6", .key = Key::Num6, .glfw_key = GLFW_KEY_6},
    {.name = "7", .key = Key::Num7, .glfw_key = GLFW_KEY_7},
    {.name = "8", .key = Key::Num8, .glfw_key = GLFW_KEY_8},
    {.name = "9", .key = Key::Num9, .glfw_key = GLFW_KEY_9},
    {.name = "a", .key = Key::A, .glfw_key = GLFW_KEY_A},
    {.name = "b", .key = Key::B, .glfw_key = GLFW_KEY_B},
    {.name = "c", .key = Key::C, .glfw_key = GLFW_KEY_C},
    {.name = "d", .key = Key::D, .glfw_key = GLFW_KEY_D},
    {.name = "e", .key = Key::E, .glfw_key = GLFW_KEY_E},
    {.name = "f", .key = Key::F, .glfw_key = GLFW_KEY_F},
    {.name = "g", .key = Key::G, .glfw_key = GLFW_KEY_G},
    {.name = "h", .key = Key::H, .glfw_key = GLFW_KEY_H},
    {.name = "i", .key = Key::I, .glfw_key = GLFW_KEY_I},
    {.name = "j", .key = Key::J, .glfw_key = GLFW_KEY_J},
    {.name = "k", .key = Key::K, .glfw_key = GLFW_KEY_K},
    {.name = "l", .key = Key::L, .glfw_key = GLFW_KEY_L},
    {.name = "m", .key = Key::M, .glfw_key = GLFW_KEY_M},
    {.name = "n", .key = Key::N, .glfw_key = GLFW_KEY_N},
    {.name = "o", .key = Key::O, .glfw_key = GLFW_KEY_O},
    {.name = "p", .key = Key::P, .glfw_key = GLFW_KEY_P},
    {.name = "q", .key = Key::Q, .glfw_key = GLFW_KEY_Q},
    {.name = "r", .key = Key::R, .glfw_key = GLFW_KEY_R},
    {.name = "s", .key = Key::S, .glfw_key = GLFW_KEY_S},
    {.name = "t", .key = Key::T, .glfw_key = GLFW_KEY_T},
    {.name = "u", .key = Key::U, .glfw_key = GLFW_KEY_U},
    {.name = "v", .key = Key::V, .glfw_key = GLFW_KEY_V},
    {.name = "w", .key = Key::W, .glfw_key = GLFW_KEY_W},
    {.name = "x", .key = Key::X, .glfw_key = GLFW_KEY_X},
    {.name = "y", .key = Key::Y, .glfw_key = GLFW_KEY_Y},
    {.name = "z", .key = Key::Z, .glfw_key = GLFW_KEY_Z},
    {.name = "f1", .key = Key::F1, .glfw_key = GLFW_KEY_F1},
    {.name = "f2", .key = Key::F2, .glfw_key = GLFW_KEY_F2},
    {.name = "f3", .key = Key::F3, .glfw_key = GLFW_KEY_F3},
    {.name = "f4", .key = Key::F4, .glfw_key = GLFW_KEY_F4},
    {.name = "f5", .key = Key::F5, .glfw_key = GLFW_KEY_F5},
    {.name = "f6", .key = Key::F6, .glfw_key = GLFW_KEY_F6},
    {.name = "f7", .key = Key::F7, .glfw_key = GLFW_KEY_F7},
    {.name = "f8", .key = Key::F8, .glfw_key = GLFW_KEY_F8},
    {.name = "f9", .key = Key::F9, .glfw_key = GLFW_KEY_F9},
    {.name = "f10", .key = Key::F10, .glfw_key = GLFW_KEY_F10},
    {.name = "f11", .key = Key::F11, .glfw_key = GLFW_KEY_F11},
    {.name = "f12", .key = Key::F12, .glfw_key = GLFW_KEY_F12},
    {.name = "keypad_0", .key = Key::Keypad0, .glfw_key = GLFW_KEY_KP_0},
    {.name = "keypad_1", .key = Key::Keypad1, .glfw_key = GLFW_KEY_KP_1},
    {.name = "keypad_2", .key = Key::Keypad2, .glfw_key = GLFW_KEY_KP_2},
    {.name = "keypad_3", .key = Key::Keypad3, .glfw_key = GLFW_KEY_KP_3},
    {.name = "keypad_4", .key = Key::Keypad4, .glfw_key = GLFW_KEY_KP_4},
    {.name = "keypad_5", .key = Key::Keypad5, .glfw_key = GLFW_KEY_KP_5},
    {.name = "keypad_6", .key = Key::Keypad6, .glfw_key = GLFW_KEY_KP_6},
    {.name = "keypad_7", .key = Key::Keypad7, .glfw_key = GLFW_KEY_KP_7},
    {.name = "keypad_8", .key = Key::Keypad8, .glfw_key = GLFW_KEY_KP_8},
    {.name = "keypad_9", .key = Key::Keypad9, .glfw_key = GLFW_KEY_KP_9},
    {.name = "keypad_decimal", .key = Key::KeypadDecimal, .glfw_key = GLFW_KEY_KP_DECIMAL},
    {.name = "keypad_divide", .key = Key::KeypadDivide, .glfw_key = GLFW_KEY_KP_DIVIDE},
    {.name = "keypad_multiply", .key = Key::KeypadMultiply, .glfw_key = GLFW_KEY_KP_MULTIPLY},
    {.name = "keypad_subtract", .key = Key::KeypadSubtract, .glfw_key = GLFW_KEY_KP_SUBTRACT},
    {.name = "keypad_add", .key = Key::KeypadAdd, .glfw_key = GLFW_KEY_KP_ADD},
    {.name = "keypad_enter", .key = Key::KeypadEnter, .glfw_key = GLFW_KEY_KP_ENTER},
    {.name = "keypad_equal", .key = Key::KeypadEqual, .glfw_key = GLFW_KEY_KP_EQUAL},
    {.name = "left_shift", .key = Key::LeftShift, .glfw_key = GLFW_KEY_LEFT_SHIFT},
    {.name = "left_ctrl", .key = Key::LeftCtrl, .glfw_key = GLFW_KEY_LEFT_CONTROL},
    {.name = "left_alt", .key = Key::LeftAlt, .glfw_key = GLFW_KEY_LEFT_ALT},
    {.name = "left_super", .key = Key::LeftSuper, .glfw_key = GLFW_KEY_LEFT_SUPER},
    {.name = "right_shift", .key = Key::RightShift, .glfw_key = GLFW_KEY_RIGHT_SHIFT},
    {.name = "right_ctrl", .key = Key::RightCtrl, .glfw_key = GLFW_KEY_RIGHT_CONTROL},
    {.name = "right_alt", .key = Key::RightAlt, .glfw_key = GLFW_KEY_RIGHT_ALT},
    {.name = "right_super", .key = Key::RightSuper, .glfw_key = GLFW_KEY_RIGHT_SUPER},
    {.name = "menu", .key = Key::Menu, .glfw_key = GLFW_KEY_MENU},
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
