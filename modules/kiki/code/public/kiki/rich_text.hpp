#pragma once

#include <optional>

#include "kiki/text_run.hpp"
#include "kiki/tree.hpp"

namespace kiki
{
struct TextFormat
{
    std::optional<StyleKey<float>> scale{};
    StyleKey<Color> color = style::Text;
    std::string marker{};
    bool bold{}, quote{}, preformatted{};
};

class RichText final : public Widget
{
public:
    using LinkHandler = std::function<void(std::string_view)>;
    explicit RichText(std::vector<TextRun> runs = {}, TextFormat format = {});
    ~RichText() override;
    void SetRuns(std::vector<TextRun> runs);
    [[nodiscard]] std::span<const TextRun> Runs() const noexcept { return runs_; }
    void SetFormat(TextFormat format);
    [[nodiscard]] const TextFormat& Format() const noexcept { return format_; }
    void OnLink(LinkHandler handler) { on_link_ = std::move(handler); }

private:
    struct Fragment;
    std::vector<TextRun> runs_;
    TextFormat format_;
    LinkHandler on_link_;
    std::vector<Fragment> fragments_;
    std::vector<Rect> regions_;
    Vec2f size_{};
    bool reflow_ = true;
    Vec2f Measure(Context&) override;
    void Paint(Context&) override;
    void Layout(Context&, float width);
};
}  // namespace kiki
