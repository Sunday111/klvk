#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <kiki/style.hpp>
#include <map>
#include <nlohmann/json_fwd.hpp>
#include <ranges>
#include <string>
#include <string_view>

namespace klvk
{
enum class KikiStyleMode : std::uint8_t
{
    Override,
    Complete
};

class KikiStyleSchema
{
public:
    KikiStyleSchema();
    void Bind(const std::string& name, kiki::StyleKey<kiki::Color> key);
    void Bind(const std::string& name, kiki::StyleKey<float> key);
    template <class T, class Decode>
        requires std::same_as<T, std::invoke_result_t<const Decode&, const nlohmann::json&>> &&
                 (!std::is_pointer_v<T> && !std::ranges::view<T>)
    void Bind(const std::string& name, kiki::StyleKey<T> key, Decode decode)
    {
        Register(
            name,
            [key = std::move(key), decode = std::move(decode)](kiki::Style& style, const nlohmann::json& value)
            { style.Set(key, decode(value)); });
    }
    [[nodiscard]] kiki::Style Load(const std::filesystem::path& path, KikiStyleMode mode = KikiStyleMode::Override)
        const;
    [[nodiscard]] kiki::Style Parse(std::string_view source, KikiStyleMode mode = KikiStyleMode::Override) const;

private:
    using Setter = std::function<void(kiki::Style&, const nlohmann::json&)>;
    void Register(const std::string& name, Setter setter);
    std::map<std::string, std::map<std::string, Setter>> groups_;
};
}  // namespace klvk
