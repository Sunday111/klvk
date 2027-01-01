#include "kiki/style.hpp"

#include <algorithm>
#include <atomic>

#include "kiki/ui.hpp"

namespace kiki
{
size_t detail::NextStyleId() noexcept
{
    static std::atomic<size_t> id{};
    return id.fetch_add(1, std::memory_order_relaxed);
}

Style::Entries& Style::Edit()
{
    if (!entries_)
    {
        entries_ = std::make_shared<Entries>();
    }
    else if (entries_.use_count() != 1)
    {
        entries_ = std::make_shared<Entries>(*entries_);
    }
    return *entries_;
}

void Style::Assign(Entry entry)
{
    auto& entries = Edit();
    auto it = std::ranges::find(entries, entry.id, &Entry::id);
    if (it == entries.end())
    {
        entries.push_back(std::move(entry));
    }
    else
    {
        *it = std::move(entry);
    }
}
void Style::Erase(size_t id)
{
    if (Find(id)) std::erase_if(Edit(), [id](const Entry& e) { return e.id == id; });
}
const std::any* Style::Find(size_t id) const noexcept
{
    if (!entries_) return nullptr;
    auto it = std::ranges::find(*entries_, id, &Entry::id);
    return it == entries_->end() ? nullptr : &it->value;
}

bool Style::SameLayout(const Style& other) const
{
    if (entries_ == other.entries_) return true;
    if (entries_)
    {
        for (auto& e : *entries_)
        {
            if (e.equal_layout)
            {
                auto value = other.Find(e.id);
                if (!value || !e.equal_layout(e.value, *value)) return false;
            }
        }
    }
    if (other.entries_)
    {
        for (auto& e : *other.entries_)
        {
            if (e.equal_layout && !Find(e.id)) return false;
        }
    }
    return true;
}

void Style::Apply(std::vector<std::any>& values) const
{
    if (entries_)
    {
        for (auto& e : *entries_)
        {
            if (e.id >= values.size()) values.resize(e.id + 1);
            values[e.id] = e.value;
        }
    }
}

void Context::SetDefaultStyle(Style style)
{
    SetStyles(std::move(style), overrides_);
}
void Context::SetStyleOverride(Style style)
{
    SetStyles(defaults_, std::move(style));
}
void Context::SetStyles(Style defaults, Style overrides)
{
    std::vector<std::any> values;
    defaults.Apply(values);
    overrides.Apply(values);
    if (!defaults_.SameLayout(defaults) || !overrides_.SameLayout(overrides)) tree.InvalidateLayout();
    defaults_ = std::move(defaults);
    overrides_ = std::move(overrides);
    values_ = std::move(values);
}

Context::StyleScope::StyleScope(Context& ui, Style style) : ui_(ui), style_(std::move(style)), previous_(ui.scope_)
{
    if (!style_.Empty()) ui.scope_ = this;
}
Context::StyleScope::~StyleScope()
{
    ui_.scope_ = previous_;
}
}  // namespace kiki
