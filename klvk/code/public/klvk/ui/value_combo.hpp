#pragma once

#include <deque>
#include <kiki/ui.hpp>
#include <string>
#include <string_view>
#include <tuple>
#include <utility>
#include <vector>

#include "klvk/error_handling.hpp"

namespace klvk
{

template <typename T>
class ValueCombo
{
public:
    explicit ValueCombo(std::string_view title) : title_(title) {}
    ValueCombo(const ValueCombo&) = delete;
    ValueCombo& operator=(const ValueCombo&) = delete;

    bool Draw(kiki::Context& ui)
    {
        return !choices_.empty() && ui.Combo<size_t>(title_, selected_, choices_).Apply(selected_);
    }

    template <typename... Args>
    T& EmplaceItem(std::string_view name, Args&&... args)
    {
        auto& item = items_.emplace_back(
            std::piecewise_construct,
            std::forward_as_tuple(name),
            std::forward_as_tuple(std::forward<Args>(args)...));
        choices_.emplace_back(item.first, choices_.size());
        return item.second;
    }

    void SetSelectedIndex(size_t index)
    {
        ErrorHandling::Ensure(index < choices_.size(), "Invalid selection {} for {}", index, title_);
        selected_ = index;
    }

    [[nodiscard]] T& GetSelectedItem() { return items_.at(selected_).second; }

private:
    std::string title_;
    std::deque<std::pair<std::string, T>> items_;
    std::vector<std::pair<std::string_view, size_t>> choices_;
    size_t selected_ = 0;
};

}  // namespace klvk
