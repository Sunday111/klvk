#include <kiki/ui.hpp>
#include <nlohmann/json.hpp>

#include "klvk/error_handling.hpp"
#include "klvk/kiki/style.hpp"
#include "klvk/platform/os/os.hpp"

namespace
{
template <class T, class Result>
concept CanBind =
    requires(klvk::KikiStyleSchema& schema, kiki::StyleKey<T> key, Result (*decode)(const nlohmann::json&)) {
        schema.Bind("custom.name", key, decode);
    };
static_assert(CanBind<std::string, std::string>);
static_assert(!CanBind<std::string_view, std::string>);
static_assert(!CanBind<std::string_view, std::string_view>);
static_assert(!CanBind<float, double>);

void Test()
{
    using klvk::ErrorHandling;
    klvk::KikiStyleSchema schema;
    kiki::Context ui;
    auto defaults =
        schema.Load(klvk::os::GetExecutableDir() / "content/kiki/style.json", klvk::KikiStyleMode::Complete);
    ui.SetDefaultStyle(defaults);
    auto text = ui.Get(kiki::style::Text);
    auto scale = ui.Get(kiki::style::Heading1);
    kiki::StyleKey<unsigned> rows(1);
    kiki::StyleKey<float> radius(1);
    schema.Bind("grid.rows", rows, [](const nlohmann::json& data) { return data.get<unsigned>(); });
    schema.Bind("grid.radius", radius);
    kiki::StyleKey<std::string> name("");
    schema.Bind("grid.name", name, [](const nlohmann::json& data) { return data.get<std::string>(); });
    auto overrides = schema.Parse(
        R"({"palette":{"text":[4,5,6,77]},"grid":{"name":"independent of the parsed JSON","rows":3,"radius":2.25}})");
    ui.SetStyleOverride(overrides);
    ErrorHandling::Ensure(ui.Get(name) == "independent of the parsed JSON", "Lost owned style string");
    ErrorHandling::Ensure(ui.Get(rows) == 3 && std::equal_to<float>{}(ui.Get(radius), 2.25f), "Extension keys");
    ErrorHandling::Ensure(ui.Get(kiki::style::Text) == kiki::Color{.r = 4, .g = 5, .b = 6, .a = 77}, "RGBA override");
    ErrorHandling::Ensure(std::equal_to<float>{}(ui.Get(kiki::style::Heading1), scale), "Lost inherited style");
    auto reject =
        [&](std::string_view input, std::string_view expected, klvk::KikiStyleMode mode = klvk::KikiStyleMode::Override)
    {
        try
        {
            ui.SetStyleOverride(schema.Parse(input, mode));
        }
        catch (const std::exception& error)
        {
            ErrorHandling::Ensure(
                std::string_view(error.what()).contains(expected),
                "Unexpected error {}",
                error.what());
            return;
        }
        throw std::runtime_error("Accepted invalid style " + std::string(input));
    };
    reject("{}", "Missing", klvk::KikiStyleMode::Complete);
    reject("[]", "object");
    reject(R"({"unknown":{}})", "unknown");
    reject(R"({"palette":{"txt":[0,1,2]}})", "palette.txt");
    reject(R"({"palette":{"text":[0,1,2],"text":[4,5,6]}})", "Duplicate");
    reject(R"({"palette":{"text":[256,1,2]}})", "palette.text");
    reject(R"({"palette":{"text":[-1,1,2]}})", "palette.text");
    reject(R"({"palette":{"text":[0,1,2.5]}})", "palette.text");
    reject(R"({"palette":{"text":[0,1]}})", "palette.text");
    reject(R"({"metrics":{"font_size":0}})", "metrics.font_size");
    reject(R"({"metrics":{"row_gap":-2}})", "metrics.row_gap");
    reject(R"({"metrics":{"disabled_opacity":1.5}})", "metrics.disabled_opacity");
    reject(R"({"metrics":{"line_height":true}})", "metrics.line_height");
    reject(R"({"rich_text":{"heading_1":1e99}})", "rich_text.heading_1");
    ErrorHandling::Ensure(ui.Get(rows) == 3, "Failed load replaced working style");
    ui.SetStyleOverride(schema.Parse("{}"));
    ErrorHandling::Ensure(ui.Get(kiki::style::Text) == text && ui.Get(rows) == 1, "Restoring defaults");
}
}  // namespace

int main()
{
    return klvk::ErrorHandling::InvokeAndCatchAll(Test);
}
