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
bool ApplyEdit(
    Context& ui,
    const KeyboardEvent& event,
    std::string& text,
    size_t& caret,
    size_t& anchor,
    bool multiline);
}  // namespace detail
}  // namespace kiki
