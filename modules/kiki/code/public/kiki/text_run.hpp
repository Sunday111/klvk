#pragma once

#include <cstdint>
#include <string>

namespace kiki
{
enum class TextStyle : std::uint8_t
{
    Plain,
    Strong,
    Emphasis,
    Strike,
    Code,
    Link
};
struct TextRun
{
    std::string text;
    TextStyle style = TextStyle::Plain;
    std::string url{};
};

}  // namespace kiki
