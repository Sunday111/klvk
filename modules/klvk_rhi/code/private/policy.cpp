#include <algorithm>
#include <fstream>
#include <klvk_rhi/policy.hpp>
#include <nlohmann/json.hpp>
#include <random>
#include <set>
#include <sstream>
#include <stdexcept>
#include <tuple>

namespace klvk::rhi
{
namespace
{
using namespace std::literals;
using Json = nlohmann::json;
namespace fs = std::filesystem;

constexpr std::array backends{"auto"sv, "vulkan"sv, "opengl"sv};
constexpr std::array policies{"auto"sv, "required"sv, "disabled"sv};

struct FeatureInfo
{
    Feature id;
    std::string_view name;
    std::string_view description;
    Backend backend = Backend::Auto;
};

constexpr std::array registry{
    FeatureInfo{.id = Feature::Depth, .name = "depth", .description = "Depth testing for 3D scenes"},
    FeatureInfo{
        .id = Feature::Wireframe,
        .name = "wireframe",
        .description = "Draw mesh edges using non-solid rasterisation"},
    FeatureInfo{.id = Feature::Compute, .name = "compute", .description = "GPU compute shaders and storage buffers"},
    FeatureInfo{
        .id = Feature::Geometry,
        .name = "geometry",
        .description = "Generate primitives with geometry shaders"},
    FeatureInfo{.id = Feature::Tessellation, .name = "tessellation", .description = "Subdivide patches on the GPU"},
    FeatureInfo{.id = Feature::Stencil, .name = "stencil", .description = "Mask drawing with a stencil attachment"},
    FeatureInfo{
        .id = Feature::FloatAccumulation,
        .name = "float_accumulation",
        .description = "Blend into floating-point colour targets"},
    FeatureInfo{
        .id = Feature::CudaInterop,
        .name = "cuda_interop",
        .description = "Share GPU buffers with CUDA on the same adapter",
        .backend = Backend::Vulkan},
    FeatureInfo{
        .id = Feature::LargePoints,
        .name = "large_points",
        .description = "Shader-controlled point sizes through 15 pixels"}};

static_assert(std::ranges::equal(Features, registry, {}, {}, &FeatureInfo::id));

template <class Enum, std::size_t N>
Enum ParseValue(const std::array<std::string_view, N>& values, std::string_view text, std::string_view field)
{
    const auto it = std::ranges::find(values, text);
    if (it == values.end()) throw std::invalid_argument("Unknown " + std::string(field) + ": " + std::string(text));
    return static_cast<Enum>(it - values.begin());
}

Json ParseObject(std::string_view text)
{
    std::vector<std::set<std::string>> keys;
    return Json::parse(
        text,
        [&](int, Json::parse_event_t event, Json& value)
        {
            if (event == Json::parse_event_t::object_start) keys.emplace_back();
            if (event == Json::parse_event_t::object_end) keys.pop_back();
            if (event == Json::parse_event_t::key && !keys.back().insert(value.get<std::string>()).second)
            {
                throw std::invalid_argument("Duplicate rendering key: " + value.get<std::string>());
            }
            return true;
        });
}
}  // namespace

std::string_view Name(Backend value)
{
    return backends.at(static_cast<std::size_t>(value));
}
std::string_view Name(Policy value)
{
    return policies.at(static_cast<std::size_t>(value));
}
std::string_view Name(Feature value)
{
    return registry.at(static_cast<std::size_t>(value)).name;
}
std::string_view Description(Feature value)
{
    return registry.at(static_cast<std::size_t>(value)).description;
}
Backend ParseBackend(std::string_view text)
{
    return ParseValue<Backend>(backends, text, "graphics backend");
}
Policy ParsePolicy(std::string_view text)
{
    return ParseValue<Policy>(policies, text, "feature policy");
}

Feature ParseFeature(std::string_view text)
{
    const auto it = std::ranges::find(registry, text, &FeatureInfo::name);
    if (it == registry.end()) throw std::invalid_argument("Unknown rendering feature: " + std::string(text));
    return it->id;
}

Resolution
Resolve(const DeviceCapabilities& device, const RenderingSettings& settings, const Requirements& requirements)
{
    Resolution result;
    auto reject = [&](const std::string& message)
    {
        if (!result.error.empty()) result.error += "; ";
        result.error += message;
    };
    if (device.backend == Backend::Auto) reject("Missing device backend");
    if (requirements.backend != Backend::Auto && device.backend != requirements.backend)
    {
        reject("Application requires " + std::string(Name(requirements.backend)));
    }
    if (settings.backend != Backend::Auto && device.backend != settings.backend)
    {
        reject("Selected backend is " + std::string(Name(settings.backend)));
    }
    for (const auto& entry : registry)
    {
        const auto id = entry.id;
        const auto i = static_cast<std::size_t>(id);
        const bool required = requirements[id] || settings[id] == Policy::Required;
        if (settings[id] == Policy::Disabled)
        {
            result.reasons[i] = "Disabled by configuration";
        }
        else if (entry.backend != Backend::Auto && entry.backend != device.backend)
        {
            result.reasons[i] = "Unavailable on this backend";
        }
        else if (!device[id])
        {
            result.reasons[i] = "Unsupported by the device or driver";
        }
        else
        {
            result.enabled[i] = true;
            result.reasons[i] = required ? "Required" : "Available";
        }
        if (required && !result.enabled[i])
        {
            reject("Required feature " + std::string(entry.name) + ": " + std::string(result.reasons[i]));
        }
    }
    result.accepted = result.error.empty();
    return result;
}

std::vector<std::size_t>
Rank(std::span<const DeviceCapabilities> devices, const RenderingSettings& settings, const Requirements& requirements)
{
    using Score = std::tuple<bool, bool, std::size_t, std::size_t>;
    std::vector<Score> candidates;
    for (std::size_t i = 0; i < devices.size(); ++i)
    {
        const auto& device = devices[i];
        auto result = Resolve(device, settings, requirements);
        if (result.accepted)
        {
            candidates.emplace_back(
                device.software,
                device.backend != Backend::Vulkan,
                std::ranges::count(result.enabled, false),
                i);
        }
    }
    std::ranges::sort(candidates);
    std::vector<std::size_t> indices;
    indices.reserve(candidates.size());
    for (const auto& score : candidates) indices.push_back(std::get<3>(score));
    return indices;
}

std::string DescribeDevice(const DeviceCapabilities& device, const Resolution& resolution, bool json)
{
    const auto& limits = device.limits;
    if (!json)
    {
        std::ostringstream text;
        text << Name(device.backend) << ' ' << device.version << " | " << device.name
             << (device.software ? " (software)" : " (hardware)") << " | " << device.driver;
        if (!resolution.accepted) text << "\nRejected: " << resolution.error;
        for (const auto feature : Features)
        {
            text << "\n  " << Name(feature) << ": " << (resolution.Enabled(feature) ? "enabled" : "disabled") << " ("
                 << resolution.Reason(feature) << ')';
        }
        text << "\n  Maximum texture size: " << limits.max_texture_size
             << "\n  Maximum sampled textures: " << limits.max_sampled_textures
             << "\n  Maximum vertex attributes: " << limits.max_vertex_attributes;
        return text.str();
    }

    Json features = Json::object();
    for (const auto feature : Features)
    {
        features[Name(feature)] = {
            {"supported", device[feature]},
            {"enabled", resolution.Enabled(feature)},
            {"reason", resolution.Reason(feature)}};
    }
    constexpr std::array format_names{"r8_unorm", "rgba8_unorm", "rgba32_float", "depth", "depth_stencil"};
    static_assert(format_names.size() == static_cast<std::size_t>(Format::Count));
    Json formats = Json::object();
    for (std::size_t i = 0; i < format_names.size(); ++i)
    {
        const auto& format = device.formats[i];
        formats[format_names[i]] = {
            {"sampled", format.sampled},
            {"attachment", format.attachment},
            {"blend", format.blend},
            {"readback", format.readback},
            {"sample_counts", format.sample_counts}};
    }
    const Json report{
        {"version", 1},
        {"backend", Name(device.backend)},
        {"name", device.name},
        {"driver", device.driver},
        {"api_version", device.version},
        {"software", device.software},
        {"accepted", resolution.accepted},
        {"error", resolution.error},
        {"features", std::move(features)},
        {"formats", std::move(formats)},
        {"limits",
         {{"max_texture_size", limits.max_texture_size},
          {"max_sampled_textures", limits.max_sampled_textures},
          {"max_vertex_attributes", limits.max_vertex_attributes},
          {"uniform_alignment", limits.uniform_alignment},
          {"storage_alignment", limits.storage_alignment},
          {"max_uniform_range", limits.max_uniform_range},
          {"max_storage_range", limits.max_storage_range},
          {"max_dispatch", limits.max_dispatch}}}};
    return report.dump(-1, ' ', false, Json::error_handler_t::replace);
}

RenderingSettings ParseSettings(std::string_view text)
{
    try
    {
        auto root = ParseObject(text);
        if (!root.is_object() || !root.contains("version") || !root.at("version").is_number_integer() ||
            root.at("version") != 1)
        {
            throw std::invalid_argument("Expected rendering settings version 1");
        }
        RenderingSettings settings;
        for (const auto& [key, value] : root.items())
        {
            if (key == "version") continue;
            if (key == "backend")
            {
                settings.backend = ParseBackend(value.get<std::string>());
            }
            else if (key == "features")
            {
                if (!value.is_object()) throw std::invalid_argument("Expected a rendering features object");
                for (const auto& [feature, policy] : value.items())
                {
                    settings[ParseFeature(feature)] = ParsePolicy(policy.get<std::string>());
                }
            }
            else
            {
                throw std::invalid_argument("Unknown rendering setting: " + key);
            }
        }
        return settings;
    }
    catch (const Json::exception& error)
    {
        throw std::invalid_argument(error.what());
    }
}

RenderingSettings LoadSettings(const fs::path& path)
{
    if (!fs::exists(path)) return {};
    std::ifstream in(path);
    if (!in) throw std::runtime_error("Could not open " + path.string());
    const std::string text{std::istreambuf_iterator<char>(in), {}};
    try
    {
        return ParseSettings(text);
    }
    catch (const std::invalid_argument& error)
    {
        throw std::invalid_argument(path.string() + ": " + error.what());
    }
}

std::string SerializeSettings(const RenderingSettings& settings)
{
    Json features = Json::object();
    for (Feature feature : Features)
    {
        if (settings[feature] != Policy::Auto) features[Name(feature)] = Name(settings[feature]);
    }
    const Json result{{"version", 1}, {"backend", Name(settings.backend)}, {"features", std::move(features)}};
    return result.dump(4) + "\n";
}

void SaveSettings(const fs::path& path, const RenderingSettings& settings)
{
    const auto text = SerializeSettings(settings);
    if (path.has_parent_path()) fs::create_directories(path.parent_path());
    std::random_device random;
    for (unsigned attempt = 0; attempt < 16; ++attempt)
    {
        auto temp = path;
        temp += "." + std::to_string(random()) + ".tmp";
        std::ofstream out(temp, std::ios::noreplace);
        if (!out)
        {
            if (fs::exists(temp)) continue;
            throw std::runtime_error("Cannot create " + temp.string());
        }
        try
        {
            out << text;
            out.close();
            if (!out) throw std::runtime_error("Cannot write " + temp.string());
            fs::rename(temp, path);
            return;
        }
        catch (...)
        {
            std::error_code ignored;
            fs::remove(temp, ignored);
            throw;
        }
    }
    throw std::runtime_error("Could not reserve a settings file near " + path.string());
}
}  // namespace klvk::rhi
