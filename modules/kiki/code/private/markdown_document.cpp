#include "kiki/markdown_document.hpp"

namespace kiki
{
namespace
{
using View = std::string_view;
bool IsSpace(char c)
{
    return c == ' ' || c == '\t';
}
View Trim(View v)
{
    while (!v.empty() && IsSpace(v.front())) v.remove_prefix(1);
    while (!v.empty() && IsSpace(v.back())) v.remove_suffix(1);
    return v;
}
void Inline(MarkdownBlock& block, View text)
{
    size_t start = 0;
    auto plain = [&](size_t end)
    {
        if (end > start) block.runs.push_back({.text = std::string(text.substr(start, end - start))});
    };
    for (size_t i = 0; i < text.size();)
    {
        auto rest = text.substr(i);
        if (rest.starts_with('\\') && rest.size() > 1 && View(R"(\*_[]`~)").contains(rest[1]))
        {
            plain(i);
            start = i + 1;
            i += 2;
            continue;
        }
        if (rest.starts_with('[') && (i == 0 || text[i - 1] != '!'))
        {
            auto split = rest.find_first_of("[]", 1);
            if (split != View::npos && split > 1 && rest.substr(split).starts_with("]("))
            {
                // Stop at the next opener as well, so unfinished links never rescan the line.
                auto end = rest.find_first_of("()[] \t", split + 2);
                if (end != View::npos && rest[end] == ')' && end > split + 2)
                {
                    plain(i);
                    block.runs.push_back(
                        {.text = std::string(rest.substr(1, split - 1)),
                         .style = TextStyle::Link,
                         .url = std::string(rest.substr(split + 2, end - split - 2))});
                    i += end + 1;
                    start = i;
                    continue;
                }
            }
        }
        View marker;
        TextStyle style = TextStyle::Plain;
        if (rest.starts_with('`'))
        {
            marker = "`";
            style = TextStyle::Code;
        }
        else if (rest.starts_with("~~"))
        {
            marker = "~~";
            style = TextStyle::Strike;
        }
        else if (rest.front() == '*' || rest.front() == '_')
        {
            if (rest.front() == '_' && i > 0 && !IsSpace(text[i - 1]) && text[i - 1] != '(')
            {
                ++i;
                continue;
            }
            bool strong = rest.size() > 1 && rest[0] == rest[1];
            marker = rest.substr(0, strong ? 2 : 1);
            style = strong ? TextStyle::Strong : TextStyle::Emphasis;
        }
        if (marker.empty())
        {
            ++i;
            continue;
        }
        auto end = rest.find(marker, marker.size());
        if (end == View::npos || end == marker.size() || (style != TextStyle::Code && IsSpace(rest[marker.size()])))
        {
            i += marker.size();
            continue;
        }
        plain(i);
        block.runs.push_back({.text = std::string(rest.substr(marker.size(), end - marker.size())), .style = style});
        i += end + marker.size();
        start = i;
    }
    plain(text.size());
}

}  // namespace

MarkdownDocument ParseMarkdown(View source)
{
    MarkdownDocument blocks;
    size_t fence = 0;
    bool join = false;
    while (!source.empty())
    {
        auto end = source.find('\n');
        auto line = source.substr(0, end);
        source.remove_prefix(end == View::npos ? source.size() : end + 1);
        if (line.ends_with('\r')) line.remove_suffix(1);
        auto trimmed = Trim(line);
        size_t ticks = 0;
        while (ticks < trimmed.size() && trimmed[ticks] == '`') ++ticks;
        if (fence)
        {
            if (ticks >= fence && ticks == trimmed.size())
            {
                fence = 0;
            }
            else
            {
                auto& runs = blocks.back().runs;
                if (runs.empty())
                {
                    runs.push_back({.text = {}, .style = TextStyle::Code});
                }
                else
                {
                    runs.front().text.push_back('\n');
                }
                runs.front().text += line;
            }
            continue;
        }
        if (ticks >= 3)
        {
            fence = ticks;
            blocks.push_back({.kind = MarkdownKind::Code});
            join = false;
            continue;
        }
        if (trimmed.empty())
        {
            join = false;
            continue;
        }
        bool continued = join;
        join = false;
        if (trimmed.size() >= 3 && View("-*_").contains(trimmed.front()) &&
            trimmed.find_first_not_of(trimmed.front()) == View::npos)
        {
            blocks.push_back({.kind = MarkdownKind::Rule});
            continue;
        }
        auto hashes = std::min(trimmed.size(), trimmed.find_first_not_of('#'));
        if (hashes >= 1 && hashes <= 6 && (hashes == trimmed.size() || IsSpace(trimmed[hashes])))
        {
            blocks.push_back({.kind = MarkdownKind::Heading, .level = static_cast<unsigned>(hashes)});
            trimmed = Trim(trimmed.substr(hashes));
            auto last = trimmed.find_last_not_of('#');
            if (last == View::npos)
            {
                trimmed = {};
            }
            else if (IsSpace(trimmed[last]))
            {
                trimmed = Trim(trimmed.substr(0, last));
            }
        }
        else if (trimmed.front() == '>')
        {
            blocks.push_back({.kind = MarkdownKind::Quote});
            trimmed = Trim(trimmed.substr(1));
        }
        else
        {
            size_t digits = trimmed.find_first_not_of("0123456789");
            bool ordered = digits > 0 && digits <= 9 && trimmed[digits] == '.';
            size_t marker = ordered ? digits + 1 : 1;
            if (trimmed.size() > marker && IsSpace(trimmed[marker]) &&
                (ordered || View("-*+").contains(trimmed.front())))
            {
                blocks.push_back(
                    {.kind = MarkdownKind::ListItem,
                     .level = 0,
                     .marker = ordered ? std::string(trimmed.substr(0, marker)) : "•"});
                trimmed = Trim(trimmed.substr(marker));
            }
            else
            {
                if (continued)
                {
                    blocks.back().runs.push_back({.text = " "});
                }
                else
                {
                    blocks.push_back({.kind = MarkdownKind::Paragraph});
                }
                join = !line.ends_with("  ");
            }
        }
        Inline(blocks.back(), trimmed);
    }
    return blocks;
}

}  // namespace kiki
