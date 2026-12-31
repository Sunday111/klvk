#pragma once

#include <array>
#include <cstdint>
#include <filesystem>
#include <span>
#include <string>
#include <string_view>
#include <vector>

namespace klvk::rhi
{
enum class Backend : std::uint8_t
{
    Auto,
    Vulkan,
    OpenGL
};
enum class Policy : std::uint8_t
{
    Auto,
    Required,
    Disabled
};
enum class Feature : std::uint8_t
{
    Depth,
    Wireframe,
    Compute,
    Geometry,
    Tessellation,
    Stencil,
    FloatAccumulation,
    CudaInterop,
    LargePoints,
    Count
};

inline constexpr auto Features = []
{
    std::array<Feature, static_cast<std::size_t>(Feature::Count)> result{};
    for (std::size_t i = 0; i < result.size(); ++i) result[i] = static_cast<Feature>(i);
    return result;
}();

[[nodiscard]] std::string_view Name(Backend);
[[nodiscard]] std::string_view Name(Policy);
[[nodiscard]] std::string_view Name(Feature);
[[nodiscard]] std::string_view Description(Feature);
[[nodiscard]] Backend ParseBackend(std::string_view);
[[nodiscard]] Policy ParsePolicy(std::string_view);
[[nodiscard]] Feature ParseFeature(std::string_view);

struct RenderingSettings
{
    Backend backend = Backend::Auto;
    std::array<Policy, Features.size()> features{};
    Policy& operator[](Feature f) { return features.at(static_cast<std::size_t>(f)); }
    Policy operator[](Feature f) const { return features.at(static_cast<std::size_t>(f)); }
    bool operator==(const RenderingSettings&) const = default;
};

struct Requirements
{
    Backend backend = Backend::Auto;
    std::array<bool, Features.size()> features{};
    bool& operator[](Feature f) { return features.at(static_cast<std::size_t>(f)); }
    bool operator[](Feature f) const { return features.at(static_cast<std::size_t>(f)); }
};

enum class Format : std::uint8_t
{
    R8Unorm,
    RGBA8Unorm,
    RGBA32Float,
    Depth,
    DepthStencil,
    Count
};
struct FormatSupport
{
    bool sampled{}, attachment{}, blend{}, readback{};
    std::uint32_t sample_counts{};
};
struct DeviceLimits
{
    std::uint32_t max_texture_size{}, max_sampled_textures{}, max_vertex_attributes{};
    std::uint64_t uniform_alignment{}, storage_alignment{}, max_uniform_range{}, max_storage_range{};
    std::array<std::uint32_t, 3> max_dispatch{};
};

// Enumerate candidates only after confirming the API version and mandatory backend prerequisites.
struct DeviceCapabilities
{
    Backend backend = Backend::Auto;
    std::string name, driver, version;
    bool software = false;
    std::array<std::uint8_t, 16> device_uuid{};
    std::array<bool, Features.size()> features{};
    DeviceLimits limits{};
    std::array<FormatSupport, static_cast<std::size_t>(Format::Count)> formats{};
    bool& operator[](Feature f) { return features.at(static_cast<std::size_t>(f)); }
    bool operator[](Feature f) const { return features.at(static_cast<std::size_t>(f)); }
    FormatSupport& operator[](Format f) { return formats.at(static_cast<std::size_t>(f)); }
    const FormatSupport& operator[](Format f) const { return formats.at(static_cast<std::size_t>(f)); }
};

struct Resolution
{
    bool accepted{};
    std::string error;
    std::array<bool, Features.size()> enabled{};
    std::array<std::string_view, Features.size()> reasons{};
    [[nodiscard]] bool Enabled(Feature f) const { return enabled.at(static_cast<std::size_t>(f)); }
    [[nodiscard]] std::string_view Reason(Feature f) const { return reasons.at(static_cast<std::size_t>(f)); }
};

[[nodiscard]] Resolution Resolve(const DeviceCapabilities&, const RenderingSettings&, const Requirements& = {});
[[nodiscard]] std::vector<std::size_t>
Rank(std::span<const DeviceCapabilities>, const RenderingSettings&, const Requirements& = {});

[[nodiscard]] std::string DescribeDevice(const DeviceCapabilities&, const Resolution&, bool json);

[[nodiscard]] RenderingSettings ParseSettings(std::string_view);
[[nodiscard]] RenderingSettings LoadSettings(const std::filesystem::path&);
[[nodiscard]] std::string SerializeSettings(const RenderingSettings&);
void SaveSettings(const std::filesystem::path&, const RenderingSettings&);
}  // namespace klvk::rhi
