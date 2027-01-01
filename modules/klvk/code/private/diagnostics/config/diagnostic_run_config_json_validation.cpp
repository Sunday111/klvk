#include <limits>
#include <numeric>
#include <set>

#include "diagnostic_run_config_json.hpp"
#include "diagnostics/capture/diagnostic_output.hpp"
#include "klvk/error_handling.hpp"

namespace klvk
{

void RunConfigJson::ValidateExitDomain(const RunConfig& config)
{
    const auto validate = [&](std::optional<u64> InputConfig::* input_trigger,
                              std::optional<u64> CaptureConfig::* capture_trigger,
                              std::optional<u64> exit_trigger,
                              std::string_view domain)
    {
        if (!exit_trigger.has_value()) return;
        for (const InputConfig& input : config.input)
        {
            const std::optional<u64>& trigger = input.*input_trigger;
            ErrorHandling::Ensure(
                trigger.has_value() && *trigger <= *exit_trigger,
                "A {}-based exit must not precede or use a different trigger domain from input",
                domain);
        }
        for (const CaptureConfig& capture : config.captures)
        {
            const std::optional<u64>& trigger = capture.*capture_trigger;
            ErrorHandling::Ensure(
                trigger.has_value() && *trigger <= *exit_trigger,
                "A {}-based exit must not precede or use a different trigger domain from a capture",
                domain);
        }
    };

    validate(&InputConfig::frame, &CaptureConfig::frame, config.exit.frame, "frame");
    validate(&InputConfig::time_ns, &CaptureConfig::time_ns, config.exit.time_ns, "time");
}

void RunConfigJson::ValidateCombination(const RunConfig& config)
{
    ErrorHandling::Ensure(
        config.presentation != Presentation::Offscreen || config.framebuffer_size.has_value(),
        "Offscreen presentation requires an explicit size");
    ErrorHandling::Ensure(
        config.captures.empty() || config.framebuffer_size.has_value(),
        "Captures require an explicit size");

    for (const InputConfig& input : config.input)
    {
        const bool mouse_input = std::holds_alternative<MouseMoveInput>(input.event) ||
                                 std::holds_alternative<MouseButtonInput>(input.event) ||
                                 std::holds_alternative<MouseScrollInput>(input.event);
        ErrorHandling::Ensure(
            !mouse_input || config.initial_cursor_position.has_value(),
            "Mouse replay requires an explicit initial_cursor_position");
    }

    if (config.video.has_value())
    {
        ErrorHandling::Ensure(
            config.presentation == Presentation::Offscreen,
            "Video capture requires offscreen presentation");
        ErrorHandling::Ensure(config.framebuffer_size.has_value(), "Video capture requires an explicit size");
        ErrorHandling::Ensure(config.clock.fixed_step_ns.has_value(), "Video capture requires a fixed clock");
        ErrorHandling::Ensure(
            *config.clock.fixed_step_ns <= static_cast<u64>(std::numeric_limits<int>::max()),
            "Video frame duration exceeds FFmpeg's timebase range");
        ErrorHandling::Ensure(
            config.video->encoding_device != VideoEncodingDevice::Gpu || config.video->encoding != VideoEncoding::Mpeg4,
            "Video codec 'mpeg4' requires device 'cpu'");
        const auto size = *config.framebuffer_size;
        ErrorHandling::Ensure(
            size.x() % 2 == 0 && size.y() % 2 == 0,
            "Video capture requires even framebuffer dimensions");
    }

    if (config.checkpoints)
    {
        ErrorHandling::Ensure(config.framebuffer_size.has_value(), "Checkpoints require an explicit size");
    }
    if (!config.captures.empty() || config.video || config.checkpoints)
    {
        constexpr u64 maximum_readback_bytes = u64{1} << 30;
        const auto size = *config.framebuffer_size;
        const u64 pixel_count = static_cast<u64>(size.x()) * size.y();
        ErrorHandling::Ensure(pixel_count <= maximum_readback_bytes / 4, "size exceeds the 1 GiB readback limit");
    }

    ErrorHandling::Ensure(
        !config.exit.after_last_capture || !config.captures.empty(),
        "exit.after_last_capture requires at least one capture");

    if (config.checkpoints.has_value())
    {
        ErrorHandling::Ensure(config.exit.frame.has_value(), "Checkpoints require a frame-based exit");
        for (const Checkpoint& checkpoint : config.checkpoints->expected)
        {
            ErrorHandling::Ensure(
                checkpoint.frame <= *config.exit.frame,
                "A checkpoint frame must not exceed the exit frame");
        }
    }

    ErrorHandling::Ensure(
        config.HasExitCondition() || config.presentation == Presentation::Visible,
        "Hidden and offscreen runs require an exit condition (--frames or --seconds)");
    if (config.exit.frame && !config.dialogs.empty())
    {
        ErrorHandling::Ensure(
            config.dialogs.back().frame <= *config.exit.frame,
            "A dialog frame must not exceed the exit frame");
    }
    if (config.ResumesLiveAfterReplay())
    {
        const u64 elapsed =
            std::accumulate(config.clock.frame_durations_ns.begin(), config.clock.frame_durations_ns.end(), u64{0});
        for (const InputConfig& input : config.input)
        {
            ErrorHandling::Ensure(
                (!input.frame || *input.frame <= config.clock.frame_durations_ns.size()) &&
                    (!input.time_ns || *input.time_ns <= elapsed),
                "Input must not extend beyond recorded frames when replay resumes live");
        }
        for (const DialogConfig& dialog : config.dialogs)
        {
            ErrorHandling::Ensure(
                dialog.frame <= config.clock.frame_durations_ns.size(),
                "Dialogs must not extend beyond recorded frames when replay resumes live");
        }
    }

    ValidateExitDomain(config);
}

void RunConfigJson::ResolvePaths(RunConfig& config, const std::filesystem::path& executable_directory)
{
    const auto resolve = [&](std::filesystem::path& value)
    {
        if (value.is_relative()) value = executable_directory / value;
        value = value.lexically_normal();
    };

    std::set<std::filesystem::path> capture_paths;
    for (CaptureConfig& capture : config.captures)
    {
        if (capture.path.empty())
        {
            capture.path = diagnostic_output::kScreenshot.Generate(executable_directory);
            capture.generated_path = true;
        }
        else
        {
            resolve(capture.path);
            ErrorHandling::Ensure(
                capture.path.has_filename() && capture.path.filename() != "." && capture.path.filename() != "..",
                "Capture requires a filename");
            if (!capture.path.has_extension()) capture.path += ".png";
            const auto extension = capture.path.extension();
            ErrorHandling::Ensure(
                extension == ".png" || extension == ".ppm",
                "Capture '{}' must use .png or .ppm",
                capture.path.string());
        }
        ErrorHandling::Ensure(
            capture_paths.insert(capture.path).second,
            "Multiple captures resolve to output path '{}'",
            capture.path.string());
    }

    if (config.video) resolve(config.video->path);
    for (DialogConfig& dialog : config.dialogs)
    {
        if (dialog.answer) resolve(*dialog.answer);
    }
}

}  // namespace klvk
