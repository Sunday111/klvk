#include "klvk/kiki/style.hpp"

#include <format>
#include <nlohmann/json.hpp>
#include <set>

#include "klvk/filesystem/filesystem.hpp"

namespace klvk
{
using Json = nlohmann::json;

KikiStyleSchema::KikiStyleSchema()
{
    namespace style = kiki::style;
    Bind("palette.panel", style::Panel);
    Bind("palette.bar", style::Bar);
    Bind("palette.window_border", style::WindowBorder);
    Bind("palette.window_shadow", style::WindowShadow);
    Bind("metrics.window_border_width", style::WindowBorderWidth);
    Bind("metrics.window_shadow_size", style::WindowShadowSize);
    Bind("palette.field", style::Field);
    Bind("palette.hover", style::Hover);
    Bind("palette.accent", style::Accent);
    Bind("palette.text", style::Text);
    Bind("palette.invalid", style::Invalid);
    Bind("metrics.font_size", style::FontSize);
    Bind("metrics.line_height", style::LineHeight);
    Bind("metrics.window_padding", style::WindowPadding);
    Bind("metrics.label_padding", style::LabelPadding);
    Bind("metrics.button_padding", style::ButtonPadding);
    Bind("metrics.row_gap", style::RowGap);
    Bind("metrics.column_gap", style::ColumnGap);
    Bind("metrics.tree_indent", style::TreeIndent);
    Bind("metrics.scrollbar_width", style::ScrollbarWidth);
    Bind("metrics.resize_grip", style::ResizeGrip);
    Bind("metrics.header_indent", style::HeaderIndent);
    Bind("metrics.checkbox_padding", style::CheckboxPadding);
    Bind("metrics.field_label_padding", style::FieldLabelPadding);
    Bind("metrics.field_label_fraction", style::FieldLabelFraction);
    Bind("metrics.disabled_opacity", style::DisabledOpacity);
    Bind("metrics.separator_thickness", style::SeparatorThickness);
    Bind("metrics.focus_thickness", style::FocusThickness);
    Bind("rich_text.heading", style::Heading);
    Bind("rich_text.marker", style::Marker);
    Bind("rich_text.link", style::Link);
    Bind("rich_text.link_hover", style::LinkHover);
    Bind("rich_text.quote", style::Quote);
    Bind("rich_text.quote_bar", style::QuoteBar);
    Bind("rich_text.strong", style::Strong);
    Bind("rich_text.emphasis", style::Emphasis);
    Bind("rich_text.strike", style::Strike);
    Bind("rich_text.code", style::Code);
    Bind("rich_text.heading_1", style::Heading1);
    Bind("rich_text.heading_2", style::Heading2);
    Bind("rich_text.heading_3", style::Heading3);
    Bind("rich_text.heading_4", style::Heading4);
    Bind("rich_text.heading_5", style::Heading5);
    Bind("rich_text.heading_6", style::Heading6);
    Bind("rich_text.block_gap", style::BlockGap);
    Bind("rich_text.list_gap", style::ListGap);
    Bind("rich_text.code_padding", style::CodePadding);
    Bind("rich_text.marker_gap", style::MarkerGap);
    Bind("rich_text.quote_indent", style::QuoteIndent);
    Bind("rich_text.quote_thickness", style::QuoteThickness);
    Bind("rich_text.strong_offset", style::StrongOffset);
    Bind("rich_text.decoration_thickness", style::DecorationThickness);
}

void KikiStyleSchema::Register(const std::string& name, Setter setter)
{
    const size_t dot = name.find('.');
    if (!dot || dot == std::string::npos || dot + 1 == name.size() || name.find('.', dot + 1) != std::string::npos)
    {
        throw std::invalid_argument("Expected a group.property style name");
    }
    if (!groups_[name.substr(0, dot)].emplace(name.substr(dot + 1), std::move(setter)).second)
    {
        throw std::invalid_argument("Duplicate style binding " + name);
    }
}

void KikiStyleSchema::Bind(const std::string& name, kiki::StyleKey<kiki::Color> key)
{
    Bind(
        name,
        key,
        [](const Json& value)
        {
            if (!value.is_array() || (value.size() != 3 && value.size() != 4))
            {
                throw std::invalid_argument("Expected RGB or RGBA");
            }
            for (const auto& channel : value)
            {
                if (!channel.is_number_unsigned() || channel.get<uint64_t>() > 255)
                {
                    throw std::invalid_argument("Expected integer channels between 0 and 255");
                }
            }
            return kiki::Color{
                .r = value[0].get<uint8_t>(),
                .g = value[1].get<uint8_t>(),
                .b = value[2].get<uint8_t>(),
                .a = value.size() == 4 ? value[3].get<uint8_t>() : uint8_t{255}};
        });
}
void KikiStyleSchema::Bind(const std::string& name, kiki::StyleKey<float> key)
{
    Bind(
        name,
        key,
        [](const Json& value)
        {
            if (!value.is_number()) throw std::invalid_argument("Expected a number");
            float number = value.get<float>();
            if (!std::isfinite(number)) throw std::invalid_argument("Expected a finite number");
            return number;
        });
}

kiki::Style KikiStyleSchema::Load(const std::filesystem::path& path, KikiStyleMode mode) const
{
    try
    {
        return Parse(Filesystem::ReadTextFile(path), mode);
    }
    catch (const std::exception& error)
    {
        throw std::runtime_error(path.string() + ": " + error.what());
    }
}

kiki::Style KikiStyleSchema::Parse(std::string_view source, KikiStyleMode mode) const
{
    std::vector<std::set<std::string>> objects;
    auto data = Json::parse(
        source,
        [&](int, Json::parse_event_t event, Json& item)
        {
            if (event == Json::parse_event_t::object_start) objects.emplace_back();
            if (event == Json::parse_event_t::object_end) objects.pop_back();
            if (event == Json::parse_event_t::key && !objects.back().insert(item.get<std::string>()).second)
            {
                throw std::invalid_argument("Duplicate style key " + item.dump());
            }
            return true;
        });
    if (!data.is_object()) throw std::invalid_argument("Expected a style object");
    kiki::Style result;
    for (const auto& [name, group] : data.items())
    {
        auto bindings = groups_.find(name);
        if (bindings == groups_.end()) throw std::invalid_argument("Unknown style group " + name);
        if (!group.is_object()) throw std::invalid_argument("Expected an object for " + name);
        for (const auto& [key, value] : group.items())
        {
            auto it = bindings->second.find(key);
            if (it == bindings->second.end())
            {
                throw std::invalid_argument(std::format("Unknown style property {}.{}", name, key));
            }
            try
            {
                it->second(result, value);
            }
            catch (const std::exception& error)
            {
                throw std::invalid_argument(std::format("{}.{}: {}", name, key, error.what()));
            }
        }
    }
    if (mode == KikiStyleMode::Complete)
    {
        for (const auto& [name, group] : groups_)
        {
            for (const auto& [key, setter] : group)
            {
                if (!data.contains(name) || !data.at(name).contains(key))
                {
                    throw std::invalid_argument(std::format("Missing style property {}.{}", name, key));
                }
            }
        }
    }
    return result;
}
}  // namespace klvk
