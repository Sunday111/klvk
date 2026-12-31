#pragma once

#include <string_view>
#include <vector>

#include "kiki/text_run.hpp"

namespace kiki
{
enum class MarkdownKind
{
    Paragraph,
    Heading,
    Quote,
    ListItem,
    Code,
    Rule
};
struct MarkdownBlock
{
    MarkdownKind kind;
    unsigned level{};
    std::string marker{};
    std::vector<TextRun> runs{};
};
using MarkdownDocument = std::vector<MarkdownBlock>;

[[nodiscard]] MarkdownDocument ParseMarkdown(std::string_view source);

}  // namespace kiki
