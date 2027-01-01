#pragma once

#include <variant>

#include "kiki/markdown_document.hpp"
#include "kiki/rich_text.hpp"

namespace kiki
{
struct MarkdownTree
{
    Handle<Column> root;
    std::vector<std::variant<Handle<RichText>, Handle<Separator>>> blocks;
};

MarkdownTree BuildMarkdown(Container& parent, MarkdownDocument document, const RichText::LinkHandler& on_link = {});
inline MarkdownTree BuildMarkdown(Container& parent, std::string_view source, const RichText::LinkHandler& on_link = {})
{
    return BuildMarkdown(parent, ParseMarkdown(source), on_link);
}
}  // namespace kiki
