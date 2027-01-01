#include "kiki/markdown.hpp"

#include <array>

namespace kiki
{
MarkdownTree BuildMarkdown(Container& parent, MarkdownDocument document, const RichText::LinkHandler& on_link)
{
    auto& tree = parent.GetTree();
    MarkdownTree result{.root = parent.Add<Column>(style::BlockGap), .blocks = {}};
    try
    {
        auto& column = tree.Get(result.root);
        result.blocks.reserve(document.size());
        Column* list = nullptr;
        for (auto& block : document)
        {
            TextFormat format;
            if (block.kind != MarkdownKind::ListItem) list = nullptr;
            switch (block.kind)
            {
            case MarkdownKind::Paragraph:
                break;
            case MarkdownKind::Heading:
            {
                static const std::array scales{
                    style::Heading1,
                    style::Heading2,
                    style::Heading3,
                    style::Heading4,
                    style::Heading5,
                    style::Heading6};
                format.scale = scales.at(block.level - 1);
                format.bold = true;
                if (block.level > 1) format.color = style::Heading;
                break;
            }
            case MarkdownKind::Quote:
                format.quote = true;
                format.color = style::Quote;
                break;
            case MarkdownKind::Code:
                format.preformatted = true;
                format.color = style::Code;
                break;
            case MarkdownKind::ListItem:
                if (!list) list = &tree.Get(column.Add<Column>(style::ListGap));
                format.marker = std::move(block.marker);
                break;
            case MarkdownKind::Rule:
                result.blocks.emplace_back(column.Add<Separator>());
                continue;
            }
            auto text = (list ? *list : column).Add<RichText>(std::move(block.runs), std::move(format));
            if (on_link) tree.Get(text).OnLink(on_link);
            result.blocks.emplace_back(text);
        }
    }
    catch (...)
    {
        tree.Destroy(result.root);
        throw;
    }
    return result;
}
}  // namespace kiki
