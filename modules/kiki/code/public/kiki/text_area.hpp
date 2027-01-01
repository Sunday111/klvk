#pragma once

#include "kiki/tree.hpp"

namespace kiki
{
// A soft-wrapping UTF-8 editor. A zero height fills the remaining space.
class TextArea final : public Widget
{
public:
    explicit TextArea(std::string_view name, std::string_view text = {});
    void SetText(std::string_view text);
    [[nodiscard]] std::string_view GetText() const noexcept { return text_; }
    void SetHeight(float height);
    [[nodiscard]] float ScrollOffset() const noexcept { return scroll_; }
    void OnChange(std::function<void(std::string_view)> callback) { change_ = std::move(callback); }

private:
    struct Row
    {
        size_t start, end;
    };
    Vec2f Measure(Context&) override;
    void Paint(Context&) override;
    void Wrap(Context&, float width);
    [[nodiscard]] size_t RowIndex(size_t position) const;
    size_t Hit(Context&, size_t row, float x) const;
    float Offset(Context&, size_t row, size_t position) const;
    bool Edit(Context&, Vec2f origin);
    std::string text_, original_;
    std::function<void(std::string_view)> change_;
    std::vector<Row> rows_;
    size_t anchor_{}, caret_{};
    float width_{}, height_{}, scroll_{};
    bool editing_{}, reset_scroll_{}, trailing_{}, navigate_{}, caret_visible_{};
};
}  // namespace kiki
