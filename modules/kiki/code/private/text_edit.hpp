#pragma once
#include <cstddef>
#include <string>
#include <string_view>

#include "kiki/input.hpp"

namespace kiki
{
class Context;
namespace detail
{
size_t Previous(std::string_view text, size_t i);
size_t Next(std::string_view text, size_t i);
struct EditEvent
{
    Key key{};
    bool shift{}, ctrl{};
    size_t offset{}, length{};
};
bool ApplyEdit(Context& ui, const EditEvent& event, std::string& text, size_t& caret, size_t& anchor, bool multiline);
}  // namespace detail
}  // namespace kiki
