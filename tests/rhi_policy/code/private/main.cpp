#include <fstream>
#include <iostream>
#include <klvk_rhi/policy.hpp>
#include <random>
#include <stdexcept>

namespace
{
namespace fs = std::filesystem;
using klvk::rhi::Backend;
using klvk::rhi::DeviceCapabilities;
using klvk::rhi::Feature;
using klvk::rhi::Features;
using klvk::rhi::Format;
using klvk::rhi::LoadSettings;
using klvk::rhi::Name;
using klvk::rhi::ParseFeature;
using klvk::rhi::ParseSettings;
using klvk::rhi::Policy;
using klvk::rhi::RenderingSettings;
using klvk::rhi::Requirements;
using klvk::rhi::Resolve;
using klvk::rhi::SaveSettings;

void Check(bool pass, const char* message)
{
    if (!pass) throw std::runtime_error(message);
}

void TestSettings()
{
    Check(ParseSettings(R"({"version":1})") == RenderingSettings{}, "Missing settings did not inherit defaults");
    auto settings =
        ParseSettings(R"({"version":1,"backend":"opengl","features":{"depth":"required","wireframe":"disabled"}})");
    Check(settings.backend == Backend::OpenGL, "Wrong graphics backend");
    Check(settings[Feature::Depth] == Policy::Required, "Lost required feature");
    Check(settings[Feature::Wireframe] == Policy::Disabled, "Lost disabled feature");
    Check(settings[Feature::Compute] == Policy::Auto, "Missing policy did not inherit auto");
    Check(ParseSettings(SerializeSettings(settings)) == settings, "Settings round trip failed");
    for (const auto feature : Features)
    {
        Check(ParseFeature(Name(feature)) == feature, "Feature name did not round trip");
        Check(!Description(feature).empty(), "Missing feature description");
        settings[feature] = Policy::Required;
    }
    Check(ParseSettings(SerializeSettings(settings)) == settings, "Feature set did not round trip");
    for (auto invalid :
         {"null",
          "{}",
          "{",
          R"({"version":2})",
          R"({"version":1.0})",
          R"({"version":1,"backend":"metal"})",
          R"({"version":1,"backend":"auto","backend":"opengl"})",
          R"({"version":1,"features":[]})",
          R"({"version":1,"device":"GPU"})",
          R"({"version":1,"features":{"wirefrme":"auto"}})",
          R"({"version":1,"features":{"compute":false}})",
          R"({"version":1,"features":{"depth":"unknown"}})",
          R"({"version":1,"features":{"depth":"auto","depth":"required"}})"})
    {
        try
        {
            (void)ParseSettings(invalid);
        }
        catch (const std::invalid_argument&)
        {
            continue;
        }
        throw std::runtime_error(std::string("Invalid settings accepted: ") + invalid);
    }
}

void TestCandidates()
{
    DeviceCapabilities vk;
    vk.backend = Backend::Vulkan;
    vk[Feature::Depth] = true;
    auto gl = vk;
    gl.backend = Backend::OpenGL;
    gl[Feature::Compute] = true;
    auto software_vk = vk, software_gl = gl;
    software_vk.software = software_gl.software = true;
    auto preferred = vk;
    preferred[Feature::Compute] = true;
    const std::array devices{software_gl, software_vk, gl, vk, preferred};

    RenderingSettings settings;
    Requirements constraints;
    constraints[Feature::Depth] = true;
    auto check = [&](const std::vector<std::size_t>& expected)
    {
        Check(Rank(devices, settings, constraints) == expected, "Unexpected adapter order");
    };
    check({4, 3, 2, 1, 0});
    settings.backend = Backend::OpenGL;
    check({2, 0});
    settings.backend = Backend::Vulkan;
    check({4, 3, 1});
    settings.backend = Backend::Auto;
    settings[Feature::Compute] = Policy::Required;
    check({4, 2, 0});
    constraints[Feature::LargePoints] = true;
    check({});
    Check(Resolve(gl, settings, constraints).error.contains("large_points"), "Missing point-size rejection");
    gl[Feature::LargePoints] = true;
    Check(Resolve(gl, settings, constraints).accepted, "Point rendering unavailable on a capable adapter");
    constraints[Feature::LargePoints] = false;
    settings[Feature::Compute] = Policy::Disabled;
    check({3, 4, 2, 1, 0});
    auto resolved = Resolve(gl, settings, constraints);
    Check(
        resolved.accepted && !resolved.Enabled(Feature::Compute) && !resolved.Reason(Feature::Compute).empty(),
        "Feature disabled without explanation");
    settings[Feature::Depth] = Policy::Disabled;
    check({});
    Check(Resolve(gl, settings, constraints).error.contains("depth"), "Required feature not reported");
    settings = {};
    constraints.backend = Backend::Vulkan;
    constraints[Feature::CudaInterop] = true;
    check({});
    vk[Feature::CudaInterop] = gl[Feature::CudaInterop] = true;
    Check(Resolve(vk, settings, constraints).accepted, "Valid interop candidate rejected");
    settings.backend = Backend::OpenGL;
    Check(!Resolve(vk, settings, constraints).accepted, "Explicit backend choice ignored");
    constraints.backend = Backend::Auto;
    Check(!Resolve(gl, settings, constraints).accepted, "CUDA interop exposed outside Vulkan");
    Check(!Resolve({}, {}).accepted, "An unidentified API is not a usable graphics device");
}

void TestReport()
{
    DeviceCapabilities gl;
    gl.backend = Backend::OpenGL;
    gl.name = "Mesa \"test\"\ndriver";
    gl[Feature::Compute] = true;
    gl[Format::RGBA8Unorm].sample_counts = 5;
    gl.limits.max_storage_range = 1ULL << 35;
    RenderingSettings settings;
    settings[Feature::Compute] = Policy::Disabled;
    settings[Feature::Depth] = Policy::Required;
    const auto resolution = Resolve(gl, settings);
    const auto report = DescribeDevice(gl, resolution, true);
    Check(report.contains(R"("name":"Mesa \"test\"\ndriver")") && !report.contains('\n'), "Bad device escaping");
    Check(report.contains(R"("accepted":false)") && report.contains(resolution.error), "Missing device rejection");
    Check(report.contains(R"("max_storage_range":34359738368)"), "Truncated device limit");
    Check(report.contains(R"("sample_counts":5)"), "Missing sample counts");
    Check(
        report.contains(R"("compute":{"enabled":false,"reason":"Disabled by configuration","supported":true})"),
        "Device support and feature policy conflated");
    const auto text = DescribeDevice(gl, resolution, false);
    Check(text.contains(gl.name) && text.contains(resolution.error), "Missing text diagnostics");
}

void TestFile()
{
    auto temp = fs::temp_directory_path() / ("klvk-rhi-policy-" + std::to_string(std::random_device{}()));
    Check(fs::create_directory(temp), "Cannot reserve temporary directory");
    struct Cleanup
    {
        fs::path dir;
        ~Cleanup()
        {
            std::error_code ignored;
            fs::remove_all(dir, ignored);
        }
    } cleanup{temp};

    const auto file = temp / "rendering.json";
    RenderingSettings settings;
    Check(LoadSettings(file) == settings && !fs::exists(file), "Missing file changed defaults");
    SaveSettings(file, settings);
    settings.backend = Backend::Vulkan;
    SaveSettings(file, settings);
    Check(LoadSettings(file) == settings, "Could not replace rendering settings");
    Check(std::ranges::distance(fs::directory_iterator(temp)) == 1, "Leaked temporary file");
}
}  // namespace

int main()
{
    try
    {
        TestCandidates();
        TestSettings();
        TestReport();
        TestFile();
        std::cout << "Rendering policy tests passed\n";
    }
    catch (const std::exception& error)
    {
        std::cerr << error.what() << '\n';
        return 1;
    }
}
