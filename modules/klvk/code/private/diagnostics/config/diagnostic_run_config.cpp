#include <array>
#include <fstream>
#include <limits>
#include <string>
#include <unordered_set>
#include <utility>

#include "clip/command.hpp"
#include "diagnostics/capture/diagnostic_output.hpp"
#include "diagnostics/config/diagnostic_run_config_json.hpp"
#include "json/json_reader.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/platform/os/os.hpp"
#include "klvk/run_config.hpp"
#include "klvk/timing/timer_manager.hpp"

namespace klvk
{
namespace
{
nlohmann::json ReadDocument(const std::filesystem::path& path)
{
    std::ifstream stream(path);
    ErrorHandling::Ensure(stream.is_open(), "Failed to open run configuration '{}'", path.string());
    std::vector<std::unordered_set<std::string>> object_keys;
    const auto callback = [&](int, nlohmann::json::parse_event_t event, nlohmann::json& parsed)
    {
        if (event == nlohmann::json::parse_event_t::object_start)
        {
            object_keys.emplace_back();
        }
        else if (event == nlohmann::json::parse_event_t::key)
        {
            const std::string key = parsed.get<std::string>();
            ErrorHandling::Ensure(
                !object_keys.empty() && object_keys.back().insert(key).second,
                "Duplicate run configuration key '{}'",
                key);
        }
        else if (event == nlohmann::json::parse_event_t::object_end)
        {
            ErrorHandling::Ensure(!object_keys.empty(), "Malformed run configuration object nesting");
            object_keys.pop_back();
        }
        return true;
    };
    try
    {
        return nlohmann::json::parse(stream, callback);
    }
    catch (const nlohmann::json::exception& exception)
    {
        ErrorHandling::ThrowWithMessage("Failed to parse run configuration '{}': {}", path.string(), exception.what());
    }
}

using Arguments = std::span<const std::string_view>;

clip::Command RunCommands(VideoEncodingDevice default_video_device)
{
    clip::Command run("run", "Run interactively or render a bounded scene.");
    clip::Command record(
        "record",
        "Record native input until the window closes. Omit FILE to save record_<hex>.json beside the executable.");
    clip::Command replay("replay", "Watch a recording or export it with its original size and timing.");
    clip::Command graphics("graphics", "Report the selected offscreen device and its features.");
    graphics.Flag("--json", "Write a machine-readable device report.");
    for (auto* command : {&run, &record, &replay, &graphics})
    {
        command->Option("--api", "auto|vulkan|opengl", "Select the rendering API. Explicit choices are strict.")
            .Option("--features", "NAME=POLICY,...", "Set feature policies to auto, required or disabled.")
            .Flag("--safe-graphics", "Ignore saved graphics settings. Explicit options still apply.");
    }
    run.Positional("CONFIG", false)
        .Option("--frames", "N", "Stop after N frames.")
        .Option("--seconds", "S", "Stop after S seconds instead of a frame count.");
    record.Positional("FILE", false)
        .Option("--config", "CONFIG", "Load initial settings for live recording.")
        .Option("--presentation", "visible", "Recording requires a visible window.");
    replay.Positional("FILE");
    for (auto* command : {&run, &record})
    {
        command->Option("--size", "WIDTHxHEIGHT", "Set the framebuffer dimensions.")
            .Option("--fps", "RATE", "Use a fixed clock. Required for video export.");
    }
    for (auto* command : {&run, &replay})
    {
        command->Option("--presentation", "visible|hidden|offscreen", "Hidden and offscreen runs require an exit.")
            .OptionalValue(
                "--video",
                "FILE.mp4",
                "Omit FILE for replay_<random>.mp4. Requires a fixed clock and even dimensions.")
            .Option("--codec", "av1|h264|mpeg4", "MPEG-4 requires CPU encoding.")
            .Option(
                "--device",
                "cpu|gpu",
                default_video_device == VideoEncodingDevice::Gpu ? "AV1 and H.264 default to GPU encoding."
                                                                 : "Defaults to CPU encoding.")
            .Option("--compression", "0..10")
            .Option("--video-ui", "on|off")
            .OptionalValue(
                "--capture",
                "FILE",
                "Save a PNG by default. Use .ppm for binary PPM. Omit FILE for screenshot_<hex>.png.")
            .Option("--capture-frame", "N", "Defaults to frame 1.")
            .Option("--checkpoint-every", "N", "Requires a frame-based exit.")
            .Option("--write-checkpoints", "FILE");
    }
    clip::Command commands(
        "--klvk",
        "Place application arguments before --klvk. Relative paths use the executable directory.");
    commands.AddCommand(std::move(run))
        .AddCommand(std::move(record))
        .AddCommand(std::move(replay))
        .AddCommand(std::move(graphics));
    return commands;
}

void ApplyGraphics(const clip::Result& options, RunArguments& result)
{
    result.safe_graphics = options.Contains("--safe-graphics");
    if (const auto api = options.Get("--api")) result.api = rhi::ParseBackend(*api);

    auto list = options.Get("--features");
    if (!list) return;
    std::array<bool, rhi::Features.size()> seen{};
    while (true)
    {
        const auto comma = list->find(',');
        const auto entry = list->substr(0, comma);
        const auto split = entry.find('=');
        ErrorHandling::Ensure(split != std::string_view::npos, "--features expects NAME=POLICY,...");
        const auto feature = rhi::ParseFeature(entry.substr(0, split));
        auto& repeated = seen.at(static_cast<size_t>(feature));
        ErrorHandling::Ensure(!repeated, "Repeated feature '{}'", rhi::Name(feature));
        repeated = true;
        result.feature_overrides.emplace_back(feature, rhi::ParsePolicy(entry.substr(split + 1)));
        if (comma == std::string_view::npos) break;
        list->remove_prefix(comma + 1);
    }
}

void ApplyVideo(const clip::Result& options, RunConfig& config, const std::filesystem::path& directory)
{
    const auto path = options.Get("--video");
    const auto codec = options.Get("--codec");
    const auto device = options.Get("--device");
    const auto compression = options.Get("--compression");
    const auto ui = options.Get("--video-ui");
    if (path)
    {
        if (!config.video) config.video.emplace();
        if (path->empty())
        {
            const auto file = options.Get("FILE");
            config.video->generated_path = true;
            config.video->path =
                diagnostic_output::kVideo.Generate(file ? (directory / *file).parent_path() : directory);
        }
        else
        {
            config.video->path = *path;
        }
        ErrorHandling::Ensure(config.video->path.extension() == ".mp4", "--video requires a .mp4 path");
        config.presentation = Presentation::Offscreen;
    }
    if (!config.video)
    {
        ErrorHandling::Ensure(
            !codec && !device && !compression && !ui,
            "--codec, --device, --compression and --video-ui require video output");
        return;
    }
    auto& video = *config.video;
    if (codec)
    {
        video.encoding = JsonReader{nlohmann::json(*codec), "--codec"}.EnumValue(
            RunConfigJson::kEncodingNames,
            RunConfigJson::kEncodingExpectation);
    }
    if (device)
    {
        video.encoding_device = JsonReader{nlohmann::json(*device), "--device"}.EnumValue(
            RunConfigJson::kEncodingDeviceNames,
            RunConfigJson::kEncodingDeviceExpectation);
    }
    if (compression)
    {
        video.compression_level =
            clip::ParseNumber<u8>(*compression, "--compression", 0, VideoConfig::kMaximumCompressionLevel);
    }
    if (ui)
    {
        ErrorHandling::Ensure(*ui == "on" || *ui == "off", "--video-ui expects on or off");
        video.include_ui = *ui == "on";
    }
}

void ApplyOutput(const clip::Result& options, RunArguments& result, const std::filesystem::path& directory)
{
    auto& config = *result.config;
    ApplyVideo(options, config, directory);
    const auto frame = options.Get("--capture-frame");
    const auto capture = options.Get("--capture");
    ErrorHandling::Ensure(!frame || capture, "--capture-frame requires --capture");
    if (capture)
    {
        CaptureConfig entry;
        entry.frame = frame ? clip::ParseNumber<u64>(*frame, "--capture-frame", 1) : 1;
        entry.path = *capture;
        config.captures.push_back(std::move(entry));
    }
    if (auto every = options.Get("--checkpoint-every"))
    {
        if (!config.checkpoints) config.checkpoints.emplace();
        config.checkpoints->every_frames = clip::ParseNumber<u64>(*every, "--checkpoint-every", 1);
        for (const auto& checkpoint : config.checkpoints->expected)
        {
            ErrorHandling::Ensure(
                checkpoint.frame % config.checkpoints->every_frames == 0,
                "--checkpoint-every conflicts with checkpoint frame {}",
                checkpoint.frame);
        }
    }
    if (auto path = options.Get("--write-checkpoints"))
    {
        ErrorHandling::Ensure(
            config.checkpoints.has_value(),
            "--write-checkpoints requires --checkpoint-every or configured checkpoints");
        result.write_checkpoints_path = (directory / *path).lexically_normal();
    }
}

void ApplyTimingAndSize(const clip::Result& options, RunConfig& config, bool recording)
{
    if (auto size = options.Get("--size"))
    {
        const auto split = size->find('x');
        ErrorHandling::Ensure(split != size->npos, "--size expects WIDTHxHEIGHT");
        constexpr auto limit = static_cast<u32>(std::numeric_limits<int>::max());
        const auto width = clip::ParseNumber<u32>(size->substr(0, split), "--size", 1, limit);
        const auto height = clip::ParseNumber<u32>(size->substr(split + 1), "--size", 1, limit);
        config.framebuffer_size = edt::Vec2<u32>{width, height};
    }
    if (auto fps = options.Get("--fps"))
    {
        ErrorHandling::Ensure(config.clock.frame_durations_ns.empty(), "--fps cannot replace recorded frame durations");
        config.clock.fixed_step_ns = RunConfigJson::StepFromFps(clip::ParseNumber<double>(*fps, "--fps"));
    }
    if (recording) return;
    const auto frames = options.Get("--frames");
    const auto seconds = options.Get("--seconds");
    ErrorHandling::Ensure(!frames || !seconds, "--frames and --seconds cannot be combined");
    if (frames || seconds) config.exit = {};
    if (frames) config.exit.frame = clip::ParseNumber<u64>(*frames, "--frames", 1);
    if (seconds)
    {
        const auto duration = clip::ParseNumber<double>(*seconds, "--seconds");
        ErrorHandling::Ensure(duration > 0, "--seconds must be positive");
        config.exit.time_ns = TimerDurationFromSeconds(duration).count();
    }
}
}  // namespace

RunConfig LoadRunConfig(const std::filesystem::path& path, const std::filesystem::path& executable_directory)
{
    const auto document = ReadDocument((executable_directory / path).lexically_normal());
    auto config = RunConfigJson::Read(JsonReader{document, "root"}, false);
    RunConfigJson::ResolvePaths(config, executable_directory);
    RunConfigJson::ValidateCombination(config);
    return config;
}

nlohmann::json RunConfigToJson(const RunConfig& config)
{
    return RunConfigJson::Write(config);
}

RunArguments ParseRunArguments(
    Arguments arguments,
    const std::filesystem::path& executable_directory,
    clip::Command application,
    VideoEncodingDevice default_video_device)
{
    application.AddNamespace(RunCommands(default_video_device));
    RunArguments result;
    result.application_arguments = application.Parse(arguments);
    result.help = std::move(result.application_arguments.help);
    const auto engine = result.application_arguments.namespaces.extract("--klvk");
    if (!result.help.empty() || engine.empty()) return result;
    const auto& options = engine.mapped();
    ApplyGraphics(options, result);
    if (options.command == "graphics")
    {
        result.graphics_probe = true;
        result.graphics_json = options.Contains("--json");
        return result;
    }
    const bool recording = options.command == "record";
    result.replay = options.command == "replay";
    auto file = options.Get("CONFIG");
    if (result.replay) file = options.Get("FILE");
    if (recording)
    {
        if (const auto output = options.Get("FILE"))
        {
            result.input_record_path = (executable_directory / *output).lexically_normal();
        }
        else
        {
            result.input_record_path = diagnostic_output::kRecording.Generate(executable_directory);
            result.generated_input_record_path = true;
        }
        file = options.Get("--config");
    }
    auto& config = result.config.emplace();
    config.show_diagnostic_window = recording;
    bool device_specified = options.Contains("--device");
    if (file)
    {
        auto document = ReadDocument((executable_directory / *file).lexically_normal());
        if (result.safe_graphics && document.is_object()) document.erase("rendering");
        config = RunConfigJson::Read(JsonReader{document, "root"}, recording);
        device_specified = device_specified || (config.video && document.at("video").contains("device"));
    }
    if (result.replay)
    {
        ErrorHandling::Ensure(
            config.framebuffer_size && config.exit.frame &&
                (config.clock.fixed_step_ns || !config.clock.frame_durations_ns.empty()),
            "Replay requires recorded size, clock and exit.frame");
        config.presentation = config.video ? Presentation::Offscreen : Presentation::Visible;
    }
    else
    {
        ApplyTimingAndSize(options, config, recording);
    }
    if (!recording) ApplyOutput(options, result, executable_directory);
    if (config.video && !device_specified && config.video->encoding != VideoEncoding::Mpeg4)
    {
        config.video->encoding_device = default_video_device;
    }
    if (auto presentation = options.Get("--presentation"))
    {
        config.presentation = JsonReader{nlohmann::json(*presentation), "--presentation"}.EnumValue(
            RunConfigJson::kPresentationNames,
            RunConfigJson::kPresentationExpectation);
    }
    if (recording)
    {
        ErrorHandling::Ensure(
            config.presentation == Presentation::Visible && !config.HasExitCondition(),
            "Recording requires visible presentation and manual termination");
        ErrorHandling::Ensure(
            config.input.empty() && config.dialogs.empty() && config.clock.frame_durations_ns.empty(),
            "Recording requires live input and a measured or fixed clock");
        ErrorHandling::Ensure(
            !config.video && !config.checkpoints && config.captures.empty(),
            "Recording cannot include video, checkpoints or captures");
    }
    RunConfigJson::ResolvePaths(config, executable_directory);
    RunConfigJson::ValidateCombination(config);
    if (const auto& path = result.write_checkpoints_path)
    {
        ErrorHandling::Ensure(
            !config.video || config.video->path != *path,
            "--write-checkpoints conflicts with video output");
        for (const auto& capture : config.captures)
        {
            ErrorHandling::Ensure(capture.path != *path, "--write-checkpoints conflicts with capture output");
        }
    }
    return result;
}

RunArguments
ParseRunArguments(int argc, char** argv, void (*configure)(clip::Command&), VideoEncodingDevice default_video_device)
{
    const auto arguments = clip::Arguments(argc, argv);
    const auto name = argc && argv[0] ? std::filesystem::path(argv[0]).filename().string() : std::string{};
    clip::Command application(name.empty() || name.find_first_of(" \t\r\n=") != name.npos ? "app" : name);
    if (configure) configure(application);
    return ParseRunArguments(arguments, os::GetExecutableDir(), std::move(application), default_video_device);
}
}  // namespace klvk
