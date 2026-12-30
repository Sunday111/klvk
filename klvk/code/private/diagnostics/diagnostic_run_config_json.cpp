#include "diagnostic_run_config_json.hpp"

#include <algorithm>
#include <cmath>
#include <limits>
#include <set>
#include <string>

#include "klvk/error_handling.hpp"
#include "klvk/timing/timer_manager.hpp"
#include "platform/input_mapping.hpp"

namespace klvk
{
u64 RunConfigJson::StepFromFps(double fps)
{
    ErrorHandling::Ensure(
        std::isfinite(fps) && fps > 0.0 && fps <= 1'000'000'000.0,
        "fps must be positive and at most 1000000000");
    return TimerDurationFromSeconds(1.0 / fps).count();
}

std::optional<u64> RunConfigJson::ReadOptionalFrame(const JsonReader& object)
{
    const auto frame = object.OptionalField("frame");
    if (!frame) return std::nullopt;
    return frame->PositiveUInt();
}

// 'time_ns' is exact and is what a recorded run emits. 'time_seconds' stays for
// hand-authored documents and is rounded to nanoseconds once, here.
std::optional<u64> RunConfigJson::ReadOptionalTime(const JsonReader& object)
{
    const auto seconds = object.OptionalField("time_seconds");
    const auto nanoseconds = object.OptionalField("time_ns");
    ErrorHandling::Ensure(
        !(seconds && nanoseconds),
        "Field '{}' must contain at most one of 'time_seconds' and 'time_ns'",
        object.Path());
    if (nanoseconds) return nanoseconds->UInt();
    if (!seconds) return std::nullopt;
    return TimerDurationFromSeconds(seconds->Number()).count();
}

RunConfigJson::Trigger RunConfigJson::ReadTrigger(const JsonReader& object)
{
    Trigger result{.frame = ReadOptionalFrame(object), .time_ns = ReadOptionalTime(object)};
    ErrorHandling::Ensure(
        result.frame.has_value() != result.time_ns.has_value(),
        "Field '{}' must contain exactly one trigger: 'frame', 'time_seconds', or 'time_ns'",
        object.Path());
    return result;
}

edt::Vec2f RunConfigJson::ReadFloatVector(const JsonReader& value)
{
    const auto elements = value.Elements();
    ErrorHandling::Ensure(elements.size() == 2, "Field '{}' must contain two numbers", value.Path());
    return {elements[0].Float(), elements[1].Float()};
}

std::optional<edt::Vec2<u32>> RunConfigJson::ReadFramebufferSize(const JsonReader& root)
{
    const auto size = root.OptionalField("size");
    if (!size) return std::nullopt;

    const auto elements = size->Elements();
    ErrorHandling::Ensure(elements.size() == 2, "Field '{}' must contain width and height", size->Path());
    const u64 width = elements[0].PositiveUInt();
    const u64 height = elements[1].PositiveUInt();
    constexpr auto maximum = static_cast<u64>(std::numeric_limits<int>::max());
    ErrorHandling::Ensure(
        width <= maximum && height <= maximum,
        "Field '{}' dimensions exceed the runtime integer size limit",
        size->Path());
    return edt::Vec2<u32>{static_cast<u32>(width), static_cast<u32>(height)};
}

ClockConfig RunConfigJson::ReadClock(const JsonReader& root)
{
    const auto clock = root.OptionalField("clock");
    if (!clock) return {};
    clock->EnsureKnownKeys({"mode", "fps", "step_ns", "frame_durations_ns", "imgui_frame_durations_seconds"});

    const std::string mode = clock->Field("mode").String();
    if (mode == "recorded")
    {
        clock->EnsureKnownKeys({"mode", "frame_durations_ns", "imgui_frame_durations_seconds"});
        ClockConfig config;
        u64 elapsed = 0;
        for (const JsonReader& duration : clock->Field("frame_durations_ns").Elements())
        {
            const u64 step = duration.UInt();
            ErrorHandling::Ensure(step > 0, "Recorded frame durations must be positive");
            ErrorHandling::Ensure(step <= std::numeric_limits<u64>::max() - elapsed, "Recorded clock overflows");
            elapsed += step;
            config.frame_durations_ns.push_back(step);
        }
        ErrorHandling::Ensure(!config.frame_durations_ns.empty(), "Recorded clock requires frame durations");
        if (const auto imgui_durations = clock->OptionalField("imgui_frame_durations_seconds"))
        {
            for (const JsonReader& duration : imgui_durations->Elements())
            {
                const float seconds = duration.Float();
                ErrorHandling::Ensure(
                    std::isfinite(seconds) && seconds > 0.f,
                    "Recorded ImGui frame durations must be finite and positive");
                config.imgui_frame_durations_seconds.push_back(seconds);
            }
            ErrorHandling::Ensure(
                config.imgui_frame_durations_seconds.size() == config.frame_durations_ns.size(),
                "Recorded application and ImGui frame durations must have equal lengths");
        }
        return config;
    }
    clock->EnsureKnownKeys({"mode", "fps", "step_ns"});
    ErrorHandling::Ensure(mode == "fixed", "Unknown clock mode '{}' (expected 'fixed' or 'recorded')", mode);

    const auto fps = clock->OptionalField("fps");
    const auto nanoseconds = clock->OptionalField("step_ns");
    ErrorHandling::Ensure(
        fps.has_value() != nanoseconds.has_value(),
        "Fixed clock requires exactly one of 'clock.fps' and 'clock.step_ns'");
    const u64 step_ns = nanoseconds ? nanoseconds->PositiveUInt() : StepFromFps(fps->Number(false));
    return {.fixed_step_ns = step_ns, .frame_durations_ns = {}, .imgui_frame_durations_seconds = {}};
}

InputConfig RunConfigJson::ReadInput(const JsonReader& value)
{
    value.EnsureObject();

    InputConfig result;
    const Trigger trigger = ReadTrigger(value);
    result.frame = trigger.frame;
    result.time_ns = trigger.time_ns;

    const std::string type = value.Field("type").String();
    if (type == "mouse_move")
    {
        value.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "type", "position"});
        result.event = MouseMoveInput{.position = ReadFloatVector(value.Field("position"))};
    }
    else if (type == "mouse_button")
    {
        value.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "type", "button", "action"});
        result.event = MouseButtonInput{
            .button = value.Field("button").EnumValue(kMouseButtonNames, kMouseButtonExpectation),
            .action = value.Field("action").EnumValue(kActionNames, kActionExpectation),
        };
    }
    else if (type == "mouse_scroll")
    {
        value.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "type", "offset"});
        result.event = MouseScrollInput{.offset = ReadFloatVector(value.Field("offset"))};
    }
    else if (type == "key")
    {
        value.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "type", "key", "action"});
        const JsonReader key_field = value.Field("key");
        const std::string key = key_field.String();
        const std::optional<Key> parsed = KeyFromName(key);
        ErrorHandling::Ensure(parsed.has_value(), "Unknown key '{}' in '{}'", key, key_field.Path());
        result.event = KeyInput{
            .key = *parsed,
            .action = value.Field("action").EnumValue(kActionNames, kActionExpectation),
        };
    }
    else if (type == "text")
    {
        value.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "type", "codepoint"});
        const JsonReader field = value.Field("codepoint");
        const u64 codepoint = field.UInt();
        ErrorHandling::Ensure(
            codepoint <= 0x10FFFF && (codepoint < 0xD800 || codepoint > 0xDFFF),
            "Field '{}' must be a Unicode scalar value",
            field.Path());
        result.event = TextInput{.codepoint = static_cast<u32>(codepoint)};
    }
    else
    {
        ErrorHandling::ThrowWithMessage(
            "Unknown input type '{}' in '{}' "
            "(expected 'mouse_move', 'mouse_button', 'mouse_scroll', 'key', or 'text')",
            type,
            value.Path());
    }
    return result;
}

CaptureConfig RunConfigJson::ReadCapture(const JsonReader& value)
{
    value.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "path", "include_ui"});

    CaptureConfig result;
    const Trigger trigger = ReadTrigger(value);
    result.frame = trigger.frame;
    result.time_ns = trigger.time_ns;

    const JsonReader path = value.Field("path");
    result.path = path.NonEmptyString();
    ErrorHandling::Ensure(result.path.extension() == ".ppm", "Field '{}' must use the .ppm extension", path.Path());

    if (const auto include_ui = value.OptionalField("include_ui")) result.include_ui = include_ui->Bool();
    return result;
}

DialogConfig RunConfigJson::ReadDialog(const JsonReader& value)
{
    value.EnsureKnownKeys({"frame", "answer"});

    DialogConfig result;
    result.frame = value.Field("frame").PositiveUInt();

    // A missing answer is the recording of a dismissed dialog, which a replay
    // has to reproduce just as faithfully as a chosen file.
    if (const auto answer = value.OptionalField("answer")) result.answer = answer->NonEmptyString();
    return result;
}

VideoConfig RunConfigJson::ReadVideo(const JsonReader& value)
{
    value.EnsureKnownKeys({"path", "codec", "device", "compression", "include_ui", "log_ffmpeg"});

    const JsonReader path = value.Field("path");
    VideoConfig result{.path = path.NonEmptyString()};
    ErrorHandling::Ensure(result.path.extension() == ".mp4", "Field '{}' must use the .mp4 extension", path.Path());

    if (const auto encoding = value.OptionalField("codec"))
    {
        result.encoding = encoding->EnumValue(kEncodingNames, kEncodingExpectation);
    }
    if (const auto device = value.OptionalField("device"))
    {
        result.encoding_device = device->EnumValue(kEncodingDeviceNames, kEncodingDeviceExpectation);
    }
    if (const auto level = value.OptionalField("compression"))
    {
        const u64 compression_level = level->UInt();
        ErrorHandling::Ensure(
            compression_level <= VideoConfig::kMaximumCompressionLevel,
            "Field '{}' must be between 0 and {}",
            level->Path(),
            VideoConfig::kMaximumCompressionLevel);
        result.compression_level = static_cast<u8>(compression_level);
    }
    if (const auto include_ui = value.OptionalField("include_ui")) result.include_ui = include_ui->Bool();
    if (const auto log_ffmpeg = value.OptionalField("log_ffmpeg")) result.log_ffmpeg = log_ffmpeg->Bool();
    return result;
}

CheckpointConfig RunConfigJson::ReadCheckpoints(const JsonReader& value)
{
    value.EnsureKnownKeys({"every_frames", "include_ui", "hashes"});

    CheckpointConfig result;
    result.every_frames = value.Field("every_frames").PositiveUInt();
    if (const auto include_ui = value.OptionalField("include_ui")) result.include_ui = include_ui->Bool();

    const auto hashes = value.OptionalField("hashes");
    if (!hashes) return result;

    std::set<u64> frames;
    for (const JsonReader& entry : hashes->Elements())
    {
        entry.EnsureKnownKeys({"frame", "hash"});
        Checkpoint checkpoint;
        checkpoint.frame = entry.Field("frame").PositiveUInt();
        ErrorHandling::Ensure(
            checkpoint.frame % result.every_frames == 0,
            "Field '{}.frame' must be a multiple of checkpoints.every_frames",
            entry.Path());
        ErrorHandling::Ensure(frames.insert(checkpoint.frame).second, "Field '{}.frame' is duplicated", entry.Path());
        checkpoint.hash = entry.Field("hash").UInt();
        result.expected.push_back(checkpoint);
    }
    std::ranges::sort(result.expected, {}, &Checkpoint::frame);
    return result;
}

void RunConfigJson::ReadExit(const JsonReader& root, RunConfig& config)
{
    const auto field = root.OptionalField("exit");
    if (!field) return;
    const JsonReader& exit = *field;
    exit.EnsureKnownKeys({"frame", "time_seconds", "time_ns", "after_last_capture"});
    config.exit.frame = ReadOptionalFrame(exit);
    config.exit.time_ns = ReadOptionalTime(exit);
    if (const auto after = exit.OptionalField("after_last_capture")) config.exit.after_last_capture = after->Bool();

    const size_t conditions = static_cast<size_t>(config.exit.frame.has_value()) +
                              static_cast<size_t>(config.exit.time_ns.has_value()) +
                              static_cast<size_t>(config.exit.after_last_capture);
    ErrorHandling::Ensure(conditions == 1, "exit must specify exactly one exit condition");
}

RunConfig RunConfigJson::Read(const JsonReader& root, bool recording)
{
    root.EnsureKnownKeys(
        {"version",
         "presentation",
         "size",
         "initial_cursor_position",
         "initial_imgui_settings",
         "show_diagnostic_window",
         "clock",
         "input",
         "captures",
         "dialogs",
         "video",
         "checkpoints",
         "exit",
         "application"});

    const u64 version = root.Field("version").UInt();
    ErrorHandling::Ensure(
        version == RunConfig::kVersion,
        "Unsupported run configuration version {} (expected {})",
        version,
        RunConfig::kVersion);

    RunConfig config;
    if (const auto presentation = root.OptionalField("presentation"))
    {
        config.presentation = presentation->EnumValue(kPresentationNames, kPresentationExpectation);
    }
    else if (root.Contains("video"))
        config.presentation = Presentation::Offscreen;
    config.show_diagnostic_window = recording;
    config.framebuffer_size = ReadFramebufferSize(root);
    if (const auto show = root.OptionalField("show_diagnostic_window")) config.show_diagnostic_window = show->Bool();
    if (const auto settings = root.OptionalField("initial_imgui_settings"))
    {
        config.initial_imgui_settings = settings->String();
    }
    if (const auto position = root.OptionalField("initial_cursor_position"))
    {
        config.initial_cursor_position = ReadFloatVector(*position);
    }
    config.clock = ReadClock(root);

    if (const auto input = root.OptionalField("input"))
    {
        for (const JsonReader& entry : input->Elements()) config.input.push_back(ReadInput(entry));
    }

    if (const auto captures = root.OptionalField("captures"))
    {
        for (const JsonReader& entry : captures->Elements()) config.captures.push_back(ReadCapture(entry));
    }

    if (const auto dialogs = root.OptionalField("dialogs"))
    {
        for (const JsonReader& entry : dialogs->Elements())
        {
            auto dialog = ReadDialog(entry);
            // Answers are served in order, so a recording whose frames run
            // backwards could not have come from a real session.
            ErrorHandling::Ensure(
                config.dialogs.empty() || config.dialogs.back().frame <= dialog.frame,
                "Field '{}.frame' goes backwards",
                entry.Path());
            config.dialogs.push_back(std::move(dialog));
        }
    }

    if (const auto video = root.OptionalField("video")) config.video = ReadVideo(*video);
    ReadExit(root, config);
    if (const auto checkpoints = root.OptionalField("checkpoints")) config.checkpoints = ReadCheckpoints(*checkpoints);
    if (const auto application = root.OptionalField("application"))
    {
        application->EnsureObject();
        config.application = application->Value();
    }

    return config;
}

}  // namespace klvk
