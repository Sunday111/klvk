#pragma once

#include <string>

namespace kiki
{
enum class TextStyle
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
