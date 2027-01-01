#include "kiki/rich_text.hpp"

#include "kiki/ui.hpp"
#include "text_edit.hpp"

namespace kiki
{
namespace
{
using View = std::string_view;
bool IsSpace(char c)
{
    return c == ' ' || c == '\t';
}
struct FontScope
{
    Context& ui;
    explicit FontScope(Context& context, const TextFormat& format) : ui(context)
    {
        ui.PushFontScale(format.scale ? ui.Get(*format.scale) : 1.f);
    }
    ~FontScope() { ui.PopFontScale(); }
};
}  // namespace

struct RichText::Fragment
{
    View text;
    const TextRun* run;
    Rect bounds;
};

RichText::RichText(std::vector<TextRun> runs, TextFormat format) : runs_(std::move(runs)), format_(std::move(format)) {}
RichText::~RichText() = default;
void RichText::SetRuns(std::vector<TextRun> runs)
{
    fragments_.clear();
    reflow_ = true;
    runs_ = std::move(runs);
    InvalidateLayout();
}
void RichText::SetFormat(TextFormat format)
{
    fragments_.clear();
    reflow_ = true;
    format_ = std::move(format);
    InvalidateLayout();
}

void RichText::Layout(Context& ui, float width)
{
    fragments_.clear();
    const float height = ui.LineHeight();
    const bool code = format_.preformatted;
    const float pad = code ? ui.Pixels(style::CodePadding) : 0;
    float left = pad;
    float y = pad;
    if (format_.quote) left += ui.Pixels(style::QuoteIndent);
    if (!format_.marker.empty())
    {
        float w = ui.Measure(format_.marker).x();
        fragments_.push_back(
            {.text = format_.marker, .run = nullptr, .bounds = {.position = {left, y}, .size = {w, height}}});
        left += w + ui.Pixels(style::MarkerGap);
    }
    const float right = std::max(left, width - pad);
    float x = left;
    bool pending_space = false;
    auto newline = [&]
    {
        x = left;
        y += height;
        pending_space = false;
    };
    float space = ui.Measure(" ").x();
    for (auto& run : runs_)
    {
        View text = run.text;
        while (!text.empty())
        {
            if (text.front() == '\n')
            {
                newline();
                text.remove_prefix(1);
                continue;
            }
            if (!code && IsSpace(text.front()))
            {
                pending_space = true;
                text.remove_prefix(1);
                continue;
            }
            float gap = pending_space && x > left ? space : 0;
            pending_space = false;
            size_t bytes = 0, last_break = 0;
            float extent = 0, break_width = 0;
            while (bytes < text.size() && text[bytes] != '\n')
            {
                auto rest = text.substr(bytes);
                if (!code && IsSpace(rest.front()))
                {
                    last_break = bytes;
                    break_width = extent;
                }
                auto length = detail::Next(rest, 0);
                auto advance = ui.Measure(rest.substr(0, length)).x();
                if (x + gap + extent + advance > right)
                {
                    if (last_break)
                    {
                        bytes = last_break;
                        extent = break_width;
                    }
                    else if (x > left)
                    {
                        bytes = 0;
                    }
                    else if (!bytes)
                    {
                        bytes = length;
                        extent = std::max(0.f, right - x);
                    }
                    break;
                }
                extent += advance;
                bytes += length;
            }
            if (bytes)
            {
                x += gap;
                fragments_.push_back(
                    {.text = text.substr(0, bytes),
                     .run = &run,
                     .bounds = {.position = {x, y}, .size = {extent, height}}});
                x += extent;
                text.remove_prefix(bytes);
            }
            if (!text.empty() && text.front() != '\n') newline();
        }
    }
    size_ = {width, y + height + pad};
}

Vec2f RichText::Measure(Context&)
{
    // Only the placement pass knows the available width, including table cells and scrollbars.
    reflow_ = true;
    return size_;
}

void RichText::Paint(Context& ui)
{
    FontScope font(ui, format_);
    float width = ui.ItemWidth();
    if (reflow_ || !std::equal_to<float>{}(width, size_.x()))
    {
        if (width > 0)
        {
            Layout(ui, width);
        }
        else
        {
            size_ = {};
        }
        reflow_ = false;
        UpdatePreferredSize(size_);
    }
    auto slot = ui.Reserve(size_.y());
    if (width <= 0 || slot.position.y() > ui.Size().y() || slot.position.y() + slot.size.y() < 0) return;
    if (format_.preformatted) ui.Fill(slot, ui.Get(style::Bar));
    if (format_.quote)
    {
        ui.Fill(
            {.position = slot.position, .size = {ui.Pixels(style::QuoteThickness), slot.size.y()}},
            ui.Get(style::QuoteBar));
    }
    const float thickness = ui.Pixels(style::DecorationThickness);
    View activated;
    const TextRun* link = nullptr;
    bool highlight = false;
    for (size_t j = 0; j < fragments_.size(); ++j)
    {
        const auto& fragment = fragments_[j];
        auto r = fragment.bounds;
        r.position += slot.position;
        if (r.position.y() + r.size.y() < 0 || r.position.y() > ui.Size().y()) continue;
        const auto* run = fragment.run;
        Color color = run ? ui.Get(format_.color) : ui.Get(style::Marker);
        auto face = run ? run->style : TextStyle::Plain;
        switch (face)
        {
        case TextStyle::Plain:
            break;
        case TextStyle::Strong:
            color = ui.Get(style::Strong);
            break;
        case TextStyle::Emphasis:
            color = ui.Get(style::Emphasis);
            break;
        case TextStyle::Strike:
            color = ui.Get(style::Strike);
            ui.Fill({.position = r.position + Vec2f{0, r.size.y() * .54f}, .size = {r.size.x(), thickness}}, color);
            break;
        case TextStyle::Code:
            color = ui.Get(style::Code);
            if (!format_.preformatted) ui.Fill(r, ui.Get(style::Field));
            break;
        case TextStyle::Link:
            color = ui.Get(style::Link);
            if (on_link_)
            {
                if (link != run)
                {
                    link = run;
                    regions_.clear();
                    for (size_t i = j; i < fragments_.size() && fragments_[i].run == run; ++i)
                    {
                        auto region = fragments_[i].bounds;
                        region.position += slot.position;
                        regions_.push_back(region);
                    }
                    ui.PushId(static_cast<size_t>(run - runs_.data()));
                    auto id = ui.Id("link");
                    if (ui.InteractRegions(id, regions_)) activated = run->url;
                    highlight = ui.Hovered() || ui.Focused(id);
                    ui.PopId();
                }
                if (highlight) color = ui.Get(style::LinkHover);
            }
            ui.Fill({.position = r.position + Vec2f{0, r.size.y() * .92f}, .size = {r.size.x(), thickness}}, color);
            break;
        }
        ui.DrawText(r, fragment.text, color);
        if (face == TextStyle::Strong || format_.bold)
        {
            r.position.x() += ui.Pixels(style::StrongOffset);
            ui.DrawText(r, fragment.text, color);
        }
    }
    if (!activated.empty())
    {
        auto handler = on_link_;
        std::string url(activated);
        handler(url);
    }
}
}  // namespace kiki
