#include <charconv>
#include <cmath>
#include <fstream>
#include <limits>
#include <map>
#include <string>
#include <unordered_set>

#include "diagnostics/diagnostic_run_config_json.hpp"
#include "json/json_reader.hpp"
#include "klvk/error_handling.hpp"
#include "klvk/platform/os/os.hpp"
#include "klvk/run_config.hpp"
#include "klvk/timing/timer_manager.hpp"

namespace klvk
{
namespace
{
RunConfig ReadConfig(const std::filesystem::path& path, bool recording)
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
        const nlohmann::json document = nlohmann::json::parse(stream, callback);
        return RunConfigJson::Read(JsonReader{document, "root"}, recording);
    }
    catch (const nlohmann::json::exception& exception)
    {
        ErrorHandling::ThrowWithMessage("Failed to parse run configuration '{}': {}", path.string(), exception.what());
    }
}

using Arguments = std::span<const std::string_view>;

std::string Help(std::string_view command)
{
    std::string result = "Place application arguments before --klvk. Relative paths use the executable directory.\n";
    if (command.empty())
    {
        return result + R"(--klvk run [CONFIG] [options]       Run interactively or render a bounded scene
--klvk record FILE [options]        Record native input until the window closes
--klvk replay FILE [options]        Watch a recording or export fixed-step video
--klvk help [run|record|replay]     Show command options
)";
    }
    if (command == "record")
    {
        return result + R"(--klvk record FILE [--config CONFIG] [--size WIDTHxHEIGHT] [--fps RATE]
Record in a visible window with measured timing. Use --fps for later video export.
)";
    }
    if (command == "run")
    {
        result += R"(--klvk run [CONFIG] [--size WIDTHxHEIGHT] [--fps RATE] [--frames N | --seconds S]
Hidden and offscreen runs require an exit condition. Offscreen runs require a size.
)";
    }
    else
    {
        ErrorHandling::Ensure(command == "replay", "Unknown klvk command '{}'. Try --klvk help", command);
        result += "--klvk replay FILE (preserves the recorded size, clock and frame count)\n";
    }
    return result + R"(  --presentation visible|hidden|offscreen
  --video FILE.mp4   Requires a fixed clock and even offscreen size
  --codec av1|h264|mpeg4  --device cpu|gpu  --compression 0..10  --video-ui on|off
  --capture FILE.ppm [--capture-frame N]   Defaults to frame 1
  --checkpoint-every N [--write-checkpoints FILE]   Requires a frame-based exit
)";
}

class Options
{
public:
    explicit Options(Arguments args)
    {
        while (!args.empty())
        {
            const auto token = args.front();
            args = args.subspan(1);
            const auto split = token.find('=');
            const auto name = token.substr(0, split);
            ErrorHandling::Ensure(name.starts_with("--") && name != "--klvk", "Unexpected argument '{}'", token);
            std::string_view value;
            if (split == token.npos)
            {
                ErrorHandling::Ensure(!args.empty(), "{} requires a value", name);
                value = args.front();
                args = args.subspan(1);
            }
            else
                value = token.substr(split + 1);
            ErrorHandling::Ensure(!value.empty() && !value.starts_with("--"), "{} requires a value", name);
            ErrorHandling::Ensure(values_.emplace(name, value).second, "{} was specified more than once", name);
        }
    }

    std::optional<std::string_view> Take(std::string_view name)
    {
        auto entry = values_.extract(name);
        if (entry.empty()) return std::nullopt;
        return entry.mapped();
    }

    void CheckRemaining(std::string_view command) const
    {
        if (!values_.empty())
        {
            ErrorHandling::ThrowWithMessage(
                "Unexpected option '{}' for {}. Try --klvk help {}",
                values_.begin()->first,
                command,
                command);
        }
    }

private:
    std::map<std::string_view, std::string_view> values_;
};

template <typename T>
T Number(std::string_view text, std::string_view option, bool allow_zero = false)
{
    T value{};
    const auto end = text.data() + text.size();
    const auto [ptr, error] = std::from_chars(text.data(), end, value);
    ErrorHandling::Ensure(
        error == std::errc{} && ptr == end && std::isfinite(value) && (allow_zero ? value >= 0 : value > 0),
        "Invalid value '{}' for {}",
        text,
        option);
    return value;
}

void ApplyVideo(Options& options, RunConfig& config)
{
    const auto path = options.Take("--video");
    const auto codec = options.Take("--codec");
    const auto device = options.Take("--device");
    const auto compression = options.Take("--compression");
    const auto ui = options.Take("--video-ui");
    if (path)
    {
        if (!config.video) config.video.emplace();
        config.video->path = *path;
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
        video.encoding = JsonReader{nlohmann::json(*codec), "--codec"}.EnumValue(
            RunConfigJson::kEncodingNames,
            RunConfigJson::kEncodingExpectation);
    if (device)
        video.encoding_device = JsonReader{nlohmann::json(*device), "--device"}.EnumValue(
            RunConfigJson::kEncodingDeviceNames,
            RunConfigJson::kEncodingDeviceExpectation);
    if (compression)
    {
        video.compression_level = Number<u8>(*compression, "--compression", true);
        ErrorHandling::Ensure(
            video.compression_level <= VideoConfig::kMaximumCompressionLevel,
            "--compression must be between 0 and {}",
            VideoConfig::kMaximumCompressionLevel);
    }
    if (ui)
    {
        ErrorHandling::Ensure(*ui == "on" || *ui == "off", "--video-ui expects on or off");
        video.include_ui = *ui == "on";
    }
}

void ApplyOutput(Options& options, RunArguments& result, const std::filesystem::path& directory)
{
    auto& config = *result.config;
    ApplyVideo(options, config);
    const auto frame = options.Take("--capture-frame");
    const auto capture = options.Take("--capture");
    ErrorHandling::Ensure(!frame || capture, "--capture-frame requires --capture");
    if (capture)
    {
        CaptureConfig entry;
        entry.frame = frame ? Number<u64>(*frame, "--capture-frame") : 1;
        entry.path = *capture;
        ErrorHandling::Ensure(entry.path.extension() == ".ppm", "--capture requires a .ppm path");
        config.captures.push_back(std::move(entry));
    }
    if (auto every = options.Take("--checkpoint-every"))
    {
        if (!config.checkpoints) config.checkpoints.emplace();
        config.checkpoints->every_frames = Number<u64>(*every, "--checkpoint-every");
        for (const auto& checkpoint : config.checkpoints->expected)
        {
            ErrorHandling::Ensure(
                checkpoint.frame % config.checkpoints->every_frames == 0,
                "--checkpoint-every conflicts with checkpoint frame {}",
                checkpoint.frame);
        }
    }
    if (auto path = options.Take("--write-checkpoints"))
    {
        ErrorHandling::Ensure(
            config.checkpoints.has_value(),
            "--write-checkpoints requires --checkpoint-every or configured checkpoints");
        result.write_checkpoints_path = (directory / *path).lexically_normal();
    }
}

void ApplyTimingAndSize(Options& options, RunConfig& config, bool recording)
{
    if (auto size = options.Take("--size"))
    {
        const auto split = size->find('x');
        ErrorHandling::Ensure(split != size->npos, "--size expects WIDTHxHEIGHT");
        const auto width = Number<u32>(size->substr(0, split), "--size");
        const auto height = Number<u32>(size->substr(split + 1), "--size");
        constexpr auto limit = static_cast<u32>(std::numeric_limits<int>::max());
        ErrorHandling::Ensure(width <= limit && height <= limit, "--size exceeds the runtime integer size limit");
        config.framebuffer_size = edt::Vec2<u32>{width, height};
    }
    if (auto fps = options.Take("--fps"))
    {
        ErrorHandling::Ensure(config.clock.frame_durations_ns.empty(), "--fps cannot replace recorded frame durations");
        config.clock.fixed_step_ns = RunConfigJson::StepFromFps(Number<double>(*fps, "--fps"));
    }
    if (recording) return;
    const auto frames = options.Take("--frames");
    const auto seconds = options.Take("--seconds");
    ErrorHandling::Ensure(!frames || !seconds, "--frames and --seconds cannot be combined");
    if (frames || seconds) config.exit = {};
    if (frames) config.exit.frame = Number<u64>(*frames, "--frames");
    if (seconds) config.exit.time_ns = TimerDurationFromSeconds(Number<double>(*seconds, "--seconds")).count();
}
}  // namespace

RunConfig LoadRunConfig(const std::filesystem::path& path, const std::filesystem::path& executable_directory)
{
    auto config = ReadConfig((executable_directory / path).lexically_normal(), false);
    RunConfigJson::ResolvePaths(config, executable_directory);
    RunConfigJson::ValidateCombination(config);
    return config;
}

nlohmann::json RunConfigToJson(const RunConfig& config)
{
    return RunConfigJson::Write(config);
}

RunArguments ParseRunArguments(Arguments arguments, const std::filesystem::path& executable_directory)
{
    RunArguments result;
    while (!arguments.empty() && arguments.front() != "--klvk")
    {
        const auto token = arguments.front();
        ErrorHandling::Ensure(
            !token.starts_with("--klvk-") && !token.starts_with("--klvk="),
            "Unknown klvk option '{}'. Try --klvk help",
            token);
        result.application_arguments.push_back(token);
        arguments = arguments.subspan(1);
    }
    if (arguments.empty()) return result;
    ErrorHandling::Ensure(arguments.size() >= 2, "--klvk requires a command. Try --klvk help");
    const auto command = arguments[1];
    arguments = arguments.subspan(2);
    if (command == "help")
    {
        ErrorHandling::Ensure(arguments.size() <= 1, "Expected --klvk help [command]");
        result.help = Help(arguments.empty() ? std::string_view{} : arguments.front());
        return result;
    }
    const bool recording = command == "record";
    result.replay = command == "replay";
    ErrorHandling::Ensure(
        recording || result.replay || command == "run",
        "Unknown klvk command '{}'. Try --klvk help",
        command);
    if (arguments.size() == 1 && arguments.front() == "--help")
    {
        result.help = Help(command);
        return result;
    }
    std::optional<std::string_view> file;
    if (!arguments.empty() && !arguments.front().starts_with("--"))
    {
        file = arguments.front();
        ErrorHandling::Ensure(!file->empty(), "{} requires a non-empty path", command);
        arguments = arguments.subspan(1);
    }
    ErrorHandling::Ensure(command == "run" || file, "{} requires a file path", command);
    Options options(arguments);
    if (recording)
    {
        result.input_record_path = (executable_directory / *file).lexically_normal();
        file = options.Take("--config");
    }
    auto& config = result.config.emplace();
    config.show_diagnostic_window = recording;
    if (file) config = ReadConfig((executable_directory / *file).lexically_normal(), recording);
    if (result.replay)
    {
        ErrorHandling::Ensure(
            config.framebuffer_size && config.exit.frame &&
                (config.clock.fixed_step_ns || !config.clock.frame_durations_ns.empty()),
            "Replay requires recorded size, clock and exit.frame");
        config.presentation = config.video ? Presentation::Offscreen : Presentation::Visible;
    }
    else
        ApplyTimingAndSize(options, config, recording);
    if (!recording) ApplyOutput(options, result, executable_directory);
    if (auto presentation = options.Take("--presentation"))
    {
        config.presentation = JsonReader{nlohmann::json(*presentation), "--presentation"}.EnumValue(
            RunConfigJson::kPresentationNames,
            RunConfigJson::kPresentationExpectation);
    }
    options.CheckRemaining(command);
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
    return result;
}

RunArguments ParseRunArguments(int argc, char** argv)
{
    ErrorHandling::Ensure(argc >= 0 && (argc == 0 || argv != nullptr), "Invalid argument list");
    std::vector<std::string_view> args;
    for (int index = 1; index < argc; ++index)
    {
        ErrorHandling::Ensure(argv[index] != nullptr, "Null command-line argument at index {}", index);
        args.emplace_back(argv[index]);
    }
    return ParseRunArguments(args, os::GetExecutableDir());
}
}  // namespace klvk
