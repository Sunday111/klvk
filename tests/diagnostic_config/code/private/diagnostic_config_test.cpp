#include <fmt/core.h>
#include <fmt/ranges.h>

#include <algorithm>
#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <span>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>
#include <vector>

#include "klvk/integral_aliases.hpp"
#include "klvk/run_config.hpp"

namespace
{

void Ensure(bool condition, std::string_view message)
{
    if (!condition) throw std::runtime_error(std::string(message));
}

void Write(const std::filesystem::path& path, std::string_view contents)
{
    std::ofstream stream(path, std::ios::trunc);
    Ensure(stream.is_open(), "failed to open diagnostic test file");
    stream << contents;
    Ensure(stream.good(), "failed to write diagnostic test file");
}

template <typename Function>
void EnsureThrows(Function&& function, std::string_view message)
{
    try
    {
        function();
    }
    catch (const std::exception&)
    {
        return;
    }
    throw std::runtime_error(std::string(message));
}

// A recorded run emits exact nanoseconds. Seconds remain available for
// hand-authored configurations, but the two spellings may not be mixed on one
// trigger and both must land on the same integer.
void TestExactNanosecondTimes()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_ns_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);

    const std::filesystem::path path = root / "nanoseconds.json";
    Write(
        path,
        R"({
            "version": 2,
            "presentation": "offscreen",
            "size": [64, 48],
            "clock": {"mode": "fixed", "step_ns": 16666667},
            "input": [{"time_ns": 1, "type": "key", "key": "w", "action": "press"}],
            "captures": [{"time_ns": 250000000, "path": "captures/exact.ppm"}],
            "exit": {"time_ns": 1000000000}
        })");
    const klvk::RunConfig config = klvk::LoadRunConfig(path, path.parent_path());
    Ensure(config.clock.fixed_step_ns == 16'666'667, "clock.step_ns was not parsed exactly");
    Ensure(config.input.front().time_ns == 1, "a one-nanosecond input trigger was not preserved");
    Ensure(config.captures.front().time_ns == 250'000'000, "capture time_ns was not parsed exactly");
    Ensure(config.exit.time_ns == 1'000'000'000, "exit time_ns was not parsed exactly");

    // The seconds spelling must round to the very same integer.
    const std::filesystem::path seconds_path = root / "seconds.json";
    Write(
        seconds_path,
        R"({
            "version": 2,
            "size": [64, 48],
            "captures": [{"time_seconds": 0.25, "path": "captures/exact.ppm"}],
            "exit": {"after_last_capture": true}
        })");
    const klvk::RunConfig seconds = klvk::LoadRunConfig(seconds_path, seconds_path.parent_path());
    Ensure(
        seconds.captures.front().time_ns == config.captures.front().time_ns,
        "the seconds and nanosecond spellings disagree");

    constexpr std::array<std::string_view, 12> invalid_documents{
        // Both spellings on one trigger.
        R"({"version":2,"size":[64,48],"captures":[{"time_seconds":0.25,"time_ns":250000000,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":2,"exit":{"time_seconds":1,"time_ns":1000000000}})",
        // Both spellings on the clock, and a clock with neither.
        R"({"version":2,"clock":{"mode":"fixed","fps":50,"step_ns":20000000},"exit":{"frame":1}})",
        R"({"version":2,"clock":{"mode":"fixed"},"exit":{"frame":1}})",
        // A nanosecond trigger must be a non-negative integer.
        R"({"version":2,"exit":{"time_ns":-1}})",
        R"({"version":2,"exit":{"time_ns":0.5}})",
        // Checkpoints need a framebuffer, a frame-based exit, and a positive period.
        R"({"version":2,"size":[64,48],"checkpoints":{"every_frames":10},"exit":{"time_ns":1}})",
        R"({"version":2,"checkpoints":{"every_frames":10},"exit":{"frame":100}})",
        R"({"version":2,"size":[64,48],"checkpoints":{"every_frames":0},"exit":{"frame":100}})",
        // A hash entry must sit on a multiple of the period and inside the run.
        R"({"version":2,"size":[64,48],"checkpoints":{"every_frames":10,"hashes":[{"frame":15,"hash":1}]},"exit":{"frame":100}})",
        R"({"version":2,"size":[64,48],"checkpoints":{"every_frames":10,"hashes":[{"frame":110,"hash":1}]},"exit":{"frame":100}})",
        R"({"version":2,"size":[64,48],"checkpoints":{"every_frames":10,"hashes":[{"frame":10,"hash":1},{"frame":10,"hash":2}]},"exit":{"frame":100}})"};
    for (size_t index = 0; index != invalid_documents.size(); ++index)
    {
        const std::filesystem::path invalid = root / ("invalid_ns_" + std::to_string(index) + ".json");
        Write(invalid, invalid_documents[index]);
        EnsureThrows(
            [&] { (void)klvk::LoadRunConfig(invalid, invalid.parent_path()); },
            "invalid nanosecond document was accepted");
    }
    std::filesystem::remove_all(root);
}

// The recorder writes configurations through RunConfigToJson and the
// replay reads them back through the parser. If the two vocabularies ever drift
// apart a recording stops replaying, so round-trip every field here.
void TestConfigSerializationRoundTrip()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_roundtrip_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);

    klvk::RunConfig original;
    original.presentation = klvk::Presentation::Offscreen;
    original.framebuffer_size = edt::Vec2<u32>{640, 480};
    original.initial_cursor_position = edt::Vec2f{123.5f, -7.25f};
    original.clock.fixed_step_ns = 16'666'667;
    original.input = {
        {.frame = 1, .time_ns = std::nullopt, .event = klvk::MouseMoveInput{.position = {12.5f, 34.25f}}},
        {.frame = 2,
         .time_ns = std::nullopt,
         .event = klvk::MouseButtonInput{.button = klvk::MouseButton::Button5, .action = klvk::InputAction::Press}},
        {.frame = 3, .time_ns = std::nullopt, .event = klvk::MouseScrollInput{.offset = {-1.5f, 2.f}}},
        {.frame = 4,
         .time_ns = std::nullopt,
         .event = klvk::KeyInput{.key = klvk::Key::LeftCtrl, .action = klvk::InputAction::Release}},
        {.frame = 4, .time_ns = std::nullopt, .event = klvk::TextInput{.codepoint = 0x1F642}}};
    original.captures = {{.frame = 5, .time_ns = std::nullopt, .path = "captures/a.ppm", .include_ui = false}};
    // A dismissed dialog is a recorded answer too, so both shapes go through.
    original.dialogs = {{.frame = 3, .answer = "presets/chosen.json"}, {.frame = 9, .answer = std::nullopt}};
    original.video = klvk::VideoConfig{
        .path = "captures/a.mp4",
        .encoding = klvk::VideoEncoding::H264,
        .encoding_device = klvk::VideoEncodingDevice::Cpu,
        .compression_level = 7,
        .include_ui = false,
        .log_ffmpeg = false};
    original.checkpoints = klvk::CheckpointConfig{
        .every_frames = 6,
        .include_ui = false,
        .expected = {{.frame = 6, .hash = 11'400'714'819'323'198'485ULL}, {.frame = 12, .hash = 1}}};
    original.exit.frame = 42;
    original.application = nlohmann::json{{"seed", 7}};

    const std::filesystem::path path = root / "roundtrip.json";
    const auto document = klvk::RunConfigToJson(original);
    Ensure(document.at("version") == 2 && document.at("size") == nlohmann::json::array({640, 480}), "wrong run schema");
    Ensure(
        document.at("video").at("codec") == "h264" && document.at("video").at("device") == "cpu" &&
            document.at("video").at("compression") == 7,
        "wrong video schema");
    Write(path, document.dump(2));
    const klvk::RunConfig parsed = klvk::LoadRunConfig(path, path.parent_path());

    Ensure(parsed.presentation == original.presentation, "presentation did not survive the round trip");
    Ensure(parsed.framebuffer_size == original.framebuffer_size, "framebuffer_size did not survive the round trip");
    Ensure(
        parsed.initial_cursor_position == original.initial_cursor_position,
        "initial cursor position did not survive the round trip");
    Ensure(parsed.clock.fixed_step_ns == original.clock.fixed_step_ns, "clock step did not survive the round trip");
    Ensure(parsed.exit.frame == original.exit.frame, "exit did not survive the round trip");
    Ensure(parsed.application == original.application, "application config did not survive the round trip");

    Ensure(parsed.input.size() == original.input.size(), "input count did not survive the round trip");
    for (size_t index = 0; index != original.input.size(); ++index)
    {
        Ensure(parsed.input[index].frame == original.input[index].frame, "an input frame did not survive");
        Ensure(parsed.input[index].time_ns == original.input[index].time_ns, "an input time did not survive");
        Ensure(parsed.input[index].event == original.input[index].event, "an input event did not survive");
    }

    // The loader resolves every path against the executable directory, so what
    // comes back is the document's relative path rooted there.
    Ensure(parsed.dialogs.size() == original.dialogs.size(), "dialog count did not survive the round trip");
    Ensure(parsed.dialogs[0].frame == original.dialogs[0].frame, "a dialog frame did not survive");
    Ensure(parsed.dialogs[0].answer == root / *original.dialogs[0].answer, "a dialog answer did not survive");
    Ensure(parsed.dialogs[1].frame == original.dialogs[1].frame, "a dismissed dialog frame did not survive");
    Ensure(!parsed.dialogs[1].answer.has_value(), "a dismissed dialog gained an answer");

    Ensure(parsed.captures.size() == 1, "capture count did not survive the round trip");
    Ensure(parsed.captures[0].frame == original.captures[0].frame, "a capture frame did not survive");
    Ensure(parsed.captures[0].path == root / original.captures[0].path, "a capture path did not survive");
    Ensure(parsed.captures[0].include_ui == original.captures[0].include_ui, "a capture include_ui did not survive");

    Ensure(parsed.checkpoints.has_value(), "checkpoints did not survive the round trip");
    Ensure(
        parsed.checkpoints->every_frames == original.checkpoints->every_frames,
        "checkpoints.every_frames did not survive");
    Ensure(
        parsed.checkpoints->include_ui == original.checkpoints->include_ui,
        "checkpoints.include_ui did not survive");
    // A 64-bit hash must survive JSON exactly; a double round trip would lose it.
    Ensure(
        parsed.checkpoints->expected == original.checkpoints->expected,
        "a 64-bit checkpoint hash did not survive the round trip exactly");

    Ensure(parsed.video.has_value(), "video did not survive the round trip");
    Ensure(parsed.video->path == root / original.video->path, "video path did not survive");
    Ensure(parsed.video->encoding == original.video->encoding, "video encoding did not survive");
    Ensure(parsed.video->encoding_device == original.video->encoding_device, "video device did not survive");
    Ensure(
        parsed.video->compression_level == original.video->compression_level,
        "video compression level did not survive");
    Ensure(parsed.video->include_ui == original.video->include_ui, "video include_ui did not survive");
    Ensure(parsed.video->log_ffmpeg == original.video->log_ffmpeg, "video log_ffmpeg did not survive");

    // Trigger domains cannot be mixed within one configuration, so exercise the
    // time domain separately - an exact nanosecond must survive serialization too.
    klvk::RunConfig timed;
    timed.framebuffer_size = edt::Vec2<u32>{64, 48};
    timed.input = {
        {.frame = std::nullopt,
         .time_ns = 250'000'001,
         .event = klvk::KeyInput{.key = klvk::Key::W, .action = klvk::InputAction::Press}}};
    timed.exit.time_ns = 1'000'000'001;

    const std::filesystem::path timed_path = root / "timed.json";
    Write(timed_path, klvk::RunConfigToJson(timed).dump(2));
    const klvk::RunConfig parsed_timed = klvk::LoadRunConfig(timed_path, timed_path.parent_path());
    Ensure(parsed_timed.input.size() == 1, "timed input did not survive the round trip");
    Ensure(parsed_timed.input[0].time_ns == 250'000'001, "an exact input nanosecond did not survive");
    Ensure(parsed_timed.exit.time_ns == 1'000'000'001, "an exact exit nanosecond did not survive");

    std::filesystem::remove_all(root);
}

void TestCommandLineParsing(const std::filesystem::path& root)
{
    const auto parse = [&](std::initializer_list<std::string_view> arguments)
    {
        clip::Command app("example");
        app.Option("--size", "COUNT");
        return klvk::ParseRunArguments(std::span{arguments.begin(), arguments.size()}, root, std::move(app));
    };
    const auto reject = [&](std::initializer_list<std::string_view> arguments)
    {
        EnsureThrows(
            [&] { (void)parse(arguments); },
            fmt::format("accepted invalid arguments: {}", fmt::join(arguments.begin(), arguments.end(), " ")));
    };
    const auto plain = parse({"--size", "128"});
    Ensure(
        !plain.config && !plain.input_record_path && !plain.write_checkpoints_path && plain.help.empty(),
        "application-only arguments started a configured run");
    Ensure(plain.application_arguments.Get("--size") == "128", "application arguments lost");

    using klvk::rhi::Backend;
    using klvk::rhi::Feature;
    using klvk::rhi::Policy;
    Ensure(!plain.api && plain.feature_overrides.empty(), "application arguments overrode graphics defaults");
    const auto probe =
        parse({"--klvk", "graphics", "--json", "--api=auto", "--features", "wireframe=disabled,depth=required"});
    Ensure(
        probe.graphics_probe && probe.graphics_json && !probe.config && probe.api == Backend::Auto,
        "graphics probe started a run or lost its options");
    Ensure(
        probe.feature_overrides.size() == 2 &&
            std::ranges::find(probe.feature_overrides, std::pair{Feature::Wireframe, Policy::Disabled}) !=
                probe.feature_overrides.end() &&
            std::ranges::find(probe.feature_overrides, std::pair{Feature::Depth, Policy::Required}) !=
                probe.feature_overrides.end(),
        "graphics feature options lost");
    reject({"--klvk", "run", "--api", "unknown"});
    reject({"--klvk", "run", "--features", "unknown=required"});
    reject({"--klvk", "run", "--features", "depth=unknown"});
    reject({"--klvk", "run", "--features", "depth=auto,depth=disabled"});
    reject({"--klvk", "run", "--features", "depth=required,"});
    reject({"--klvk", "run", "--features", "depth"});
    reject({"--klvk", "run", "--json"});

    const auto combined = parse({"--help"});
    Ensure(
        !combined.config && combined.help.contains("--size COUNT") && combined.help.contains("--klvk record"),
        "combined help omitted a namespace");
    const auto help = parse({"--klvk", "help"});
    Ensure(!help.help.contains("--size COUNT"), "engine help included application options");
    Ensure(!help.config && help.help.contains("record") && help.help.contains("replay"), "missing command list");
    Ensure(parse({"--klvk", "help", "record"}).help.contains("--config"), "missing recording help");
    Ensure(parse({"--klvk", "replay", "--help"}).help.contains("--video"), "missing replay help");
    Ensure(!parse({"--klvk", "help", "replay"}).help.contains("--size"), "replay advertised a size override");
    Ensure(!parse({"--klvk", "help", "record"}).help.contains("--frames"), "record advertised automatic exit");
    const auto joined = parse({"--klvk", "run", "--size=64x48", "--frames=2", "--presentation=offscreen"});
    Ensure(
        joined.config->framebuffer_size == edt::Vec2<u32>{64, 48} && joined.config->exit.frame == 2,
        "joined options lost their values");

    const auto bare = parse({"--klvk", "record"});
    const auto& destination = bare.input_record_path.value();
    Ensure(
        bare.generated_input_record_path && destination.parent_path() == root &&
            destination.filename().string().starts_with("record_") && destination.extension() == ".json" &&
            !std::filesystem::exists(destination),
        "automatic recording did not select a free JSON beside the executable");

    const auto both = parse({"--size=128", "--klvk", "run", "--size=64x48"});
    Ensure(
        both.application_arguments.Get("--size") == "128" && both.application_arguments.namespaces.empty() &&
            both.config->framebuffer_size == edt::Vec2<u32>{64, 48},
        "engine options leaked into application arguments");
    const auto live = parse({"--size", "128", "--klvk", "record", "session.json"});
    Ensure(live.application_arguments.Get("--size") == "128", "application options crossed the namespace");
    Ensure(
        !live.generated_input_record_path && live.input_record_path == root / "session.json",
        "recording path was not executable-relative");
    Ensure(
        live.config && live.config->presentation == klvk::Presentation::Visible && !live.config->HasExitCondition() &&
            !live.config->clock.fixed_step_ns && live.config->show_diagnostic_window,
        "interactive recording did not preserve live defaults");

    Write(root / "base.json", R"({"version":2,"size":[64,48],"application":{"seed":7}})");
    const auto fixed = parse({"--klvk", "record", "--config", "base.json", "--fps", "60"});
    Ensure(
        fixed.config && fixed.config->clock.fixed_step_ns == 16'666'667 && !fixed.config->HasExitCondition() &&
            fixed.config->framebuffer_size == edt::Vec2<u32>{64, 48} && fixed.config->application.at("seed") == 7,
        "fixed recording lost configuration or manual termination");

    Write(root / "session.json", R"({
        "version":2, "presentation":"offscreen", "size":[64,48],
        "clock":{"mode":"fixed","fps":50}, "exit":{"frame":3},
        "captures":[{"frame":1,"path":"first.ppm"}], "application":{"seed":7}
    })");
    auto recording = klvk::LoadRunConfig(root / "session.json", root);
    auto& settings = recording.rendering.emplace();
    settings.backend = Backend::OpenGL;
    settings[Feature::Wireframe] = Policy::Disabled;
    Write(root / "graphics.json", klvk::RunConfigToJson(recording).dump());
    const auto recorded = parse({"--klvk", "replay", "graphics.json"});
    Ensure(
        recorded.config->rendering == settings && !recorded.api && recorded.feature_overrides.empty(),
        "recorded graphics settings were lost");
    const auto override_api =
        parse({"--klvk", "replay", "graphics.json", "--api", "vulkan", "--features", "wireframe=auto"});
    Ensure(
        override_api.api == Backend::Vulkan &&
            std::ranges::find(override_api.feature_overrides, std::pair{Feature::Wireframe, Policy::Auto}) !=
                override_api.feature_overrides.end(),
        "CLI did not override recorded graphics settings");
    const auto safe = parse({"--klvk", "replay", "graphics.json", "--safe-graphics", "--api=auto"});
    Ensure(
        safe.safe_graphics && !safe.config->rendering && safe.api == Backend::Auto && safe.feature_overrides.empty(),
        "safe mode ignored explicit options or reapplied saved policies");
    auto outdated = klvk::RunConfigToJson(recording);
    outdated["rendering"]["backend"] = "retired";
    Write(root / "outdated.json", outdated.dump());
    reject({"--klvk", "replay", "outdated.json"});
    const auto recovered = parse({"--klvk", "replay", "outdated.json", "--safe-graphics", "--api=opengl"});
    Ensure(
        !recovered.config->rendering && recovered.api == Backend::OpenGL &&
            recovered.config->application.at("seed") == 7 && recovered.config->exit.frame == 3,
        "safe mode failed to recover a recording with obsolete graphics settings");
    outdated["size"] = "invalid";
    Write(root / "invalid-size.json", outdated.dump());
    reject({"--klvk", "replay", "invalid-size.json", "--safe-graphics"});
    const auto watch = parse({"--klvk", "replay", "session.json"});
    Ensure(
        watch.replay && watch.config && watch.config->presentation == klvk::Presentation::Visible &&
            watch.config->clock.fixed_step_ns == 20'000'000 && watch.config->exit.frame == 3,
        "watching a recording changed its timing or hid the window");
    const auto recordings = root / "recordings";
    std::filesystem::create_directories(recordings);
    std::filesystem::copy_file(root / "session.json", recordings / "demo.json");
    const auto automatic = parse({"--klvk", "replay", "recordings/demo.json", "--video"});
    const auto& generated = automatic.config->video.value();
    Ensure(
        generated.generated_path && generated.path.parent_path() == recordings &&
            generated.path.filename().string().starts_with("replay_") && generated.path.extension() == ".mp4" &&
            !std::filesystem::exists(generated.path),
        "automatic replay output did not select a free MP4 beside the recording");
    const auto named = parse({"--klvk", "replay", "recordings/demo.json", "--video=chosen.mp4"});
    Ensure(
        !named.config->video->generated_path && named.config->video->path == root / "chosen.mp4",
        "explicit video filename lost precedence");
    reject({"--klvk", "replay", "session.json", "--video="});
    reject({"--klvk", "replay", "session.json", "--video", "--video"});
    using Device = klvk::VideoEncodingDevice;
    const auto gpu_default = [&](std::initializer_list<std::string_view> arguments)
    {
        return klvk::ParseRunArguments(
            std::span{arguments.begin(), arguments.size()},
            root,
            clip::Command("example"),
            Device::Gpu);
    };
    Ensure(
        gpu_default({"--klvk", "replay", "session.json", "--video", "out.mp4"}).config->video->encoding_device ==
            Device::Gpu,
        "replay ignored the application's default encoder");
    Ensure(
        gpu_default({"--klvk", "run", "session.json", "--video", "out.mp4", "--device", "cpu"})
                .config->video->encoding_device == Device::Cpu,
        "the application default overrode --device");
    Write(root / "implicit.json", R"({
        "version":2, "size":[64,48], "clock":{"mode":"fixed","fps":60},
        "exit":{"frame":3}, "video":{"path":"out.mp4","codec":"h264"}
    })");
    Ensure(
        gpu_default({"--klvk", "run", "implicit.json"}).config->video->encoding_device == Device::Gpu,
        "configured video ignored the application's default encoder");
    Ensure(
        gpu_default({"--klvk", "run", "implicit.json", "--codec", "mpeg4"}).config->video->encoding_device ==
            Device::Cpu,
        "MPEG-4 selected a hardware encoder");
    Write(root / "explicit.json", R"({
        "version":2, "size":[64,48], "clock":{"mode":"fixed","fps":60},
        "exit":{"frame":3}, "video":{"path":"out.mp4","device":"cpu"}
    })");
    Ensure(
        gpu_default({"--klvk", "run", "explicit.json"}).config->video->encoding_device == Device::Cpu,
        "the application default overrode video.device");
    Ensure(
        gpu_default({"--klvk", "run", "explicit.json", "--device", "gpu"}).config->video->encoding_device ==
            Device::Gpu,
        "video.device overrode --device");

    const auto export_video = parse(
        {"--klvk",
         "replay",
         "session.json",
         "--video",
         "movie.mp4",
         "--codec",
         "h264",
         "--device",
         "gpu",
         "--compression",
         "8",
         "--video-ui",
         "off"});
    Ensure(
        export_video.config && export_video.config->presentation == klvk::Presentation::Offscreen &&
            export_video.config->video.has_value(),
        "video export did not select offscreen presentation");
    const auto& video = *export_video.config->video;
    Ensure(
        video.path == root / "movie.mp4" && video.encoding == klvk::VideoEncoding::H264 &&
            video.encoding_device == klvk::VideoEncodingDevice::Gpu && video.compression_level == 8 &&
            !video.include_ui,
        "video options were lost");

    const auto run = parse(
        {"--klvk",
         "run",
         "session.json",
         "--size",
         "80x60",
         "--fps",
         "25",
         "--frames",
         "5",
         "--presentation",
         "hidden",
         "--capture-frame",
         "4",
         "--capture",
         "added.ppm",
         "--write-checkpoints",
         "checked.json",
         "--checkpoint-every",
         "2"});
    const auto& config = run.config.value();
    Ensure(
        !run.replay && config.presentation == klvk::Presentation::Hidden && config.exit.frame == 5 &&
            config.framebuffer_size == edt::Vec2<u32>{80, 60} && config.clock.fixed_step_ns == 40'000'000 &&
            config.application.at("seed") == 7,
        "explicit overrides lost precedence or application data");
    Ensure(
        config.captures.size() == 2 && config.captures[0].path == root / "first.ppm" &&
            config.captures[1].path == root / "added.ppm" && config.captures[1].frame == 4,
        "command line capture replaced a configured capture");
    Ensure(
        config.checkpoints && config.checkpoints->every_frames == 2 &&
            run.write_checkpoints_path == root / "checked.json",
        "checkpoint outputs were not resolved");
    const auto timed = parse({"--klvk", "run", "base.json", "--seconds", "0.25"});
    Ensure(timed.config && timed.config->exit.time_ns == 250'000'000, "seconds were not converted to nanoseconds");
    const auto first = parse({"--klvk", "run", "base.json", "--frames", "1", "--capture", "first.ppm"});
    Ensure(
        first.config && first.config->captures.size() == 1 && first.config->captures.front().frame == 1,
        "a screenshot did not default to the first frame");

    const auto screenshot = parse({"--klvk", "run", "session.json", "--capture", "--capture-frame", "2"});
    const auto& shot = screenshot.config->captures.back();
    Ensure(
        shot.generated_path && shot.frame == 2 && shot.path.parent_path() == root &&
            shot.path.filename().string().starts_with("screenshot_") && shot.path.extension() == ".png" &&
            !std::filesystem::exists(shot.path),
        "automatic capture did not choose a free PNG");
    Ensure(
        !klvk::RunConfigToJson(*screenshot.config).at("captures").back().contains("path"),
        "generated filename became an explicit overwrite target");
    const auto named_shot = parse({"--klvk", "run", "session.json", "--capture=folder/scene"});
    Ensure(
        named_shot.config->captures.back().path == root / "folder/scene.png",
        "extensionless capture did not select PNG");
    Write(
        root / "shots.json",
        R"({"version":2,"size":[8,8],"captures":[{"frame":1,"path":"a"},{"frame":1,"path":"b.ppm"},{"frame":1}],"exit":{"after_last_capture":true}})");
    const auto shots = parse({"--klvk", "run", "shots.json"});
    const auto& outputs = shots.config->captures;
    Ensure(
        outputs[0].path == root / "a.png" && outputs[1].path == root / "b.ppm" && outputs[2].generated_path &&
            outputs[2].path.extension() == ".png",
        "JSON capture format selection failed");
    reject({"--klvk", "run", "shots.json", "--capture", "a.png"});
    reject({"--klvk", "run", "session.json", "--capture", "image.jpg"});
    reject({"--klvk", "run", "session.json", "--capture", "dir/"});

    Write(root / "measured.json", R"({
        "version":2,"size":[64,48],"clock":{"mode":"recorded","frame_durations_ns":[5000000]},"exit":{"frame":1}
    })");
    reject({"--klvk", "replay", "measured.json", "--video"});
    reject({"--klvk", "replay", "measured.json", "--video", "measured.mp4"});
    reject({"--klvk", "replay", "measured.json", "--fps", "60", "--video", "measured.mp4"});
    reject({"--klvk-diagnostics", "base.json"});
    reject({"--klvk-record-input=test.json"});
    reject({"--klvk"});
    reject({"--klvk", "unknown"});
    reject({"--klvk", "help", "unknown"});
    reject({"--klvk", "record", "test.json", "--presentation", "hidden"});
    reject({"--klvk", "replay"});
    reject({"--klvk", "replay", "session.json", "--size", "12x18"});
    reject({"--klvk", "replay", "session.json", "--fps", "25"});
    reject({"--klvk", "replay", "session.json", "--frames", "2"});
    reject({"--klvk", "run", "--klvk", "run"});
    reject({"--klvk", "run", "--seed", "7"});
    reject({"--klvk", "run", "--size"});
    reject({"--klvk", "run", "--size", "1x2x3"});
    reject({"--klvk", "run", "--size", "0x8"});
    reject({"--klvk", "run", "--presentation", "hidden"});
    reject({"--klvk", "run", "--presentation", "offscreen", "--size", "4x4"});
    reject({"--klvk", "run", "--presentation", "windowed"});
    reject({"--klvk", "run", "--frames", "2", "--frames", "3"});
    reject({"--klvk", "run", "--frames", "2", "--seconds", "1"});
    reject({"--klvk", "run", "--frames", "18446744073709551616"});
    reject({"--klvk", "run", "--frames", "-1"});
    reject({"--klvk", "run", "--fps", "0"});
    reject({"--klvk", "run", "session.json", "--fps", "0.1", "--video", "slow.mp4"});
    reject({"--klvk", "run", "--fps", "60hz"});
    reject({"--klvk", "run", "--seconds", "nan"});
    reject({"--klvk", "run", "--codec", "mpeg4"});
    reject({"--klvk", "run", "base.json", "--frames", "2", "--video", "test.mp4"});
    reject({"--klvk", "run", "session.json", "--video", "test.mp4", "--video-ui", "maybe"});
    reject({"--klvk", "run", "session.json", "--video", "test.mp4", "--compression", "11"});
    reject({"--klvk", "run", "session.json", "--video", "test.mp4", "--size", "65x48"});
    reject({"--klvk", "run", "session.json", "--capture-frame", "1"});
    reject({"--klvk", "run", "session.json", "--capture", "late.ppm", "--capture-frame", "4"});
    reject({"--klvk", "run", "session.json", "--seconds", "1"});
    reject({"--klvk", "run", "base.json", "--seconds", "1", "--checkpoint-every", "1"});
    reject(
        {"--klvk",
         "run",
         "session.json",
         "--video",
         "out.mp4",
         "--checkpoint-every",
         "1",
         "--write-checkpoints",
         "./out.mp4"});
    reject(
        {"--klvk",
         "run",
         "session.json",
         "--capture",
         "out.ppm",
         "--checkpoint-every",
         "1",
         "--write-checkpoints",
         "./out.ppm"});
    reject({"--klvk", "run", "session.json", "--write-checkpoints", "hashes.json"});
}

void TestVisibleReplayWithoutExit()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() / ("klvk_live_replay_" + std::to_string(nonce) + ".json");
    nlohmann::json document = {
        {"version", 2},
        {"presentation", "visible"},
        {"clock", {{"mode", "recorded"}, {"frame_durations_ns", {10, 20}}}}};
    const auto load = [&](const nlohmann::json& value)
    {
        Write(path, value.dump());
        return klvk::LoadRunConfig(path, path.parent_path());
    };
    auto config = load(document);
    Ensure(config.ResumesLiveAfterReplay(), "visible replay without exit did not enable live continuation");
    const auto round_trip = klvk::RunConfigToJson(config);
    Ensure(!round_trip.contains("exit"), "serialization invented an exit condition");
    Ensure(load(round_trip).ResumesLiveAfterReplay(), "live continuation did not round-trip");
    for (const auto& exit : std::vector<nlohmann::json>{{{"frame", 5}}, {{"time_ns", 60}}})
    {
        auto with_exit = document;
        with_exit["exit"] = exit;
        Ensure(!load(with_exit).ResumesLiveAfterReplay(), "recording end overrode an explicit exit condition");
    }
    auto after_capture = document;
    after_capture["size"] = {64, 48};
    after_capture["captures"] = {{{"frame", 5}, {"path", "end.ppm"}}};
    after_capture["exit"] = {{"after_last_capture", true}};
    Ensure(!load(after_capture).ResumesLiveAfterReplay(), "recording end overrode capture-based exit");
    const auto override_presentation = [&](std::string_view presentation)
    {
        const std::array<std::string_view, 5> arguments{"--klvk", "run", path.native(), "--presentation", presentation};
        return klvk::ParseRunArguments(arguments, path.parent_path()).config.value();
    };
    Write(path, document.dump());
    EnsureThrows(
        [&] { (void)override_presentation("hidden"); },
        "a headless presentation override bypassed the required exit");
    auto offscreen = document;
    offscreen["presentation"] = "offscreen";
    Write(path, offscreen.dump());
    Ensure(
        override_presentation("visible").ResumesLiveAfterReplay(),
        "visible presentation override was validated after the original presentation");
    auto invalid = document;
    invalid["exit"] = nlohmann::json::object();
    EnsureThrows([&] { (void)load(invalid); }, "empty exit was accepted");
    auto fixed = document;
    fixed["clock"] = {{"mode", "fixed"}, {"step_ns", 16'666'667}};
    const auto fixed_config = load(fixed);
    Ensure(!fixed_config.HasExitCondition() && !fixed_config.ResumesLiveAfterReplay(), "unexpected fixed-clock exit");
    Ensure(load(klvk::RunConfigToJson(fixed_config)).clock.fixed_step_ns == 16'666'667, "fixed step lost");
    for (const auto* presentation : {"hidden", "offscreen"})
    {
        invalid = document;
        invalid["presentation"] = presentation;
        invalid["size"] = {64, 48};
        EnsureThrows([&] { (void)load(invalid); }, "headless replay without exit was accepted");
        invalid["clock"] = fixed["clock"];
        EnsureThrows([&] { (void)load(invalid); }, "headless fixed clock without exit was accepted");
    }
    invalid = document;
    invalid.erase("clock");
    Ensure(!load(invalid).HasExitCondition(), "a visible live session gained an exit condition");
    for (const auto& trigger : std::vector<nlohmann::json>{{{"frame", 3}}, {{"time_ns", 31}}})
    {
        invalid = document;
        auto input = trigger;
        input.update({{"type", "key"}, {"key", "w"}, {"action", "press"}});
        invalid["input"] = {input};
        EnsureThrows([&] { (void)load(invalid); }, "input beyond the live handover was accepted");
    }
    invalid = document;
    invalid["dialogs"] = {{{"frame", 3}}};
    EnsureThrows([&] { (void)load(invalid); }, "dialog beyond the live handover was accepted");
    std::filesystem::remove(path);
}

void Run()
{
    TestVisibleReplayWithoutExit();
    TestConfigSerializationRoundTrip();
    TestExactNanosecondTimes();
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_config_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);
    TestCommandLineParsing(root);
    const std::filesystem::path valid_path = root / "valid.json";
    Write(
        valid_path,
        R"({
            "version": 2,
            "presentation": "hidden",
            "size": [320, 240],
            "initial_cursor_position": [100, 40],
            "clock": {"mode": "fixed", "fps": 60},
            "input": [
                {"frame": 1, "type": "mouse_move", "position": [123.5, 45.25]},
                {"frame": 2, "type": "mouse_button", "button": "left", "action": "press"},
                {"frame": 3, "type": "mouse_button", "button": "button5", "action": "release"},
                {"time_seconds": 0.25, "type": "mouse_scroll", "offset": [-1.5, 2]},
                {"time_seconds": 0.5, "type": "key", "key": "left_ctrl", "action": "press"},
                {"time_seconds": 0.5, "type": "key", "key": "w", "action": "release"}
            ],
            "captures": [
                {"frame": 2, "path": "captures/test.ppm", "include_ui": false},
                {"time_seconds": 0.25, "path": "captures/at-time-1.ppm"},
                {"time_seconds": 0.5, "path": "captures/at-time-2.ppm"}
            ],
            "exit": {"after_last_capture": true},
            "application": {"seed": 7}
        })");
    const klvk::RunConfig config = klvk::LoadRunConfig(valid_path, valid_path.parent_path());
    Ensure(config.presentation == klvk::Presentation::Hidden, "presentation was not parsed");
    Ensure(config.framebuffer_size == edt::Vec2<u32>{320, 240}, "framebuffer size was not parsed");
    Ensure(config.clock.fixed_step_ns.has_value(), "fixed clock was not parsed");
    Ensure(config.input.size() == 6, "input events were not parsed");
    const auto& mouse_move = std::get<klvk::MouseMoveInput>(config.input[0].event);
    Ensure(mouse_move.position == edt::Vec2f{123.5f, 45.25f}, "mouse position was not parsed");
    const auto& mouse_press = std::get<klvk::MouseButtonInput>(config.input[1].event);
    Ensure(
        mouse_press.button == klvk::MouseButton::Left && mouse_press.action == klvk::InputAction::Press,
        "mouse button press was not parsed");
    const auto& mouse_release = std::get<klvk::MouseButtonInput>(config.input[2].event);
    Ensure(
        mouse_release.button == klvk::MouseButton::Button5 && mouse_release.action == klvk::InputAction::Release,
        "mouse button release was not parsed");
    const auto& mouse_scroll = std::get<klvk::MouseScrollInput>(config.input[3].event);
    Ensure(mouse_scroll.offset == edt::Vec2f{-1.5f, 2.f}, "mouse scroll was not parsed");
    const auto& ctrl_press = std::get<klvk::KeyInput>(config.input[4].event);
    Ensure(
        ctrl_press.key == klvk::Key::LeftCtrl && ctrl_press.action == klvk::InputAction::Press,
        "modifier key press was not parsed");
    const auto& key_release = std::get<klvk::KeyInput>(config.input[5].event);
    Ensure(
        key_release.key == klvk::Key::W && key_release.action == klvk::InputAction::Release,
        "key release was not parsed");
    Ensure(config.captures.size() == 3 && config.captures.front().frame == 2, "captures were not parsed");
    Ensure(!config.captures.front().include_ui, "include_ui was not parsed");
    Ensure(config.captures[1].time_ns == 250'000'000, "first time-point capture was not parsed");
    Ensure(config.captures[2].time_ns == 500'000'000, "second time-point capture was not parsed");
    Ensure(config.exit.after_last_capture, "exit condition was not parsed");
    Ensure(config.application.at("seed") == 7, "application configuration was not preserved");

    const std::filesystem::path offscreen_path = root / "offscreen.json";
    Write(
        offscreen_path,
        R"({
            "version": 2,
            "presentation": "offscreen",
            "size": [64, 48],
            "clock": {"mode": "fixed", "fps": 50},
            "video": {
                "path": "captures/run.mp4",
                "codec": "mpeg4",
                "device": "cpu",
                "compression": 7,
                "include_ui": false,
                "log_ffmpeg": true
            },
            "exit": {"frame": 1}
        })");
    const klvk::RunConfig offscreen = klvk::LoadRunConfig(offscreen_path, offscreen_path.parent_path());
    Ensure(offscreen.presentation == klvk::Presentation::Offscreen, "offscreen presentation was not parsed");
    Ensure(offscreen.video.has_value(), "video capture was not parsed");
    Ensure(offscreen.video->path == root / "captures/run.mp4", "video path was not resolved");
    Ensure(offscreen.video->encoding == klvk::VideoEncoding::Mpeg4, "video encoding was not parsed");
    Ensure(offscreen.video->encoding_device == klvk::VideoEncodingDevice::Cpu, "video encoding device was not parsed");
    Ensure(offscreen.video->compression_level == 7, "video compression level was not parsed");
    Ensure(!offscreen.video->include_ui, "video include_ui was not parsed");
    Ensure(offscreen.video->log_ffmpeg, "video log_ffmpeg was not parsed");

    const std::filesystem::path gpu_video_path = root / "gpu_video.json";
    Write(
        gpu_video_path,
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"gpu.mp4","codec":"h264","device":"gpu"},"exit":{"frame":1}})");
    const klvk::RunConfig gpu_video = klvk::LoadRunConfig(gpu_video_path, gpu_video_path.parent_path());
    Ensure(
        gpu_video.video.has_value() && gpu_video.video->encoding == klvk::VideoEncoding::H264,
        "H.264 video encoding was not parsed");
    Ensure(
        gpu_video.video->encoding_device == klvk::VideoEncodingDevice::Gpu,
        "GPU video encoding device was not parsed");

    const std::filesystem::path default_video_path = root / "default_video.json";
    Write(
        default_video_path,
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"default.mp4"},"exit":{"frame":1}})");
    const klvk::RunConfig default_video = klvk::LoadRunConfig(default_video_path, default_video_path.parent_path());
    Ensure(
        default_video.video.has_value() && default_video.video->log_ffmpeg,
        "video logging is not enabled by default");
    Ensure(default_video.video->encoding == klvk::VideoEncoding::Av1, "AV1 is not the default video encoding");
    Ensure(
        default_video.video->encoding_device == klvk::VideoEncodingDevice::Cpu,
        "CPU is not the default video encoding device");
    Ensure(default_video.video->compression_level == 3, "the default video compression level is not 3");

    const std::filesystem::path quiet_video_path = root / "quiet_video.json";
    Write(
        quiet_video_path,
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"quiet.mp4","log_ffmpeg":false},"exit":{"frame":1}})");
    const klvk::RunConfig quiet_video = klvk::LoadRunConfig(quiet_video_path, quiet_video_path.parent_path());
    Ensure(quiet_video.video.has_value() && !quiet_video.video->log_ffmpeg, "video logging could not be disabled");

    for (std::string_view event :
         {R"({"type":"mouse_move","position":[1,2]})",
          R"({"type":"mouse_button","button":"left","action":"press"})",
          R"({"type":"mouse_scroll","offset":[0,1]})"})
    {
        auto input = nlohmann::json::parse(event);
        input["frame"] = 1;
        nlohmann::json document = {{"version", 2}, {"input", {input}}, {"exit", {{"frame", 1}}}};
        Write(valid_path, document.dump());
        bool rejected = false;
        try
        {
            (void)klvk::LoadRunConfig(valid_path, root);
        }
        catch (const std::exception& error)
        {
            rejected = std::string_view{error.what()}.find("initial_cursor_position") != std::string_view::npos;
        }
        Ensure(rejected, "mouse replay without an initial cursor position was not clearly rejected");
        document["initial_cursor_position"] = {0, 0};
        Write(valid_path, document.dump());
        Ensure(
            klvk::LoadRunConfig(valid_path, root).input.size() == 1,
            "mouse replay with an initial cursor position was not accepted");
    }

    const std::array invalid_documents{
        R"({"version":1,"exit":{"frame":1}})",
        R"({"version":2,"framebuffer_size":[64,48],"exit":{"frame":1}})",
        R"({"version":2,"clock":{"mode":"fixed","step_seconds":0.02},"exit":{"frame":1}})",
        R"({"version":2,"size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","encoding":"mpeg4"},"exit":{"frame":1}})",
        R"({"version":2,"size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","encoding_device":"cpu"},"exit":{"frame":1}})",
        R"({"version":2,"size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","compression_level":3},"exit":{"frame":1}})",
        R"({"version":2,"size":[1,1],"captures":[{"frame":1,"time_seconds":0,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":2,"captures":[{"frame":1,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":2,"size":[1,1],"captures":[{"frame":1,"path":"a.ppm"},{"frame":2,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":2,"unknown":true,"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","exit":{"frame":1}})",
        R"({"version":2,"presentation":"invalid","exit":{"frame":1}})",
        R"({"version":2,"version":2,"exit":{"frame":1}})",
        R"({"version":18446744073709551615,"exit":{"frame":1}})",
        R"({"version":2,"clock":{"mode":"fixed","fps":1e-300},"exit":{"frame":1}})",
        R"({"version":2,"clock":{"mode":"fixed","fps":1e300},"exit":{"frame":1}})",
        R"({"version":2,"size":[2147483647,2147483647],"captures":[{"frame":1,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":2,"size":[1,1],"captures":[{"frame":0,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":2,"input":{},"exit":{"frame":1}})",
        R"({"version":2,"input":[{"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"time_seconds":0,"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"unknown"}],"exit":{"frame":1}})",
        R"({"version":2,"initial_cursor_position":[1],"exit":{"frame":1}})",
        R"({"version":2,"initial_cursor_position":[1,"x"],"exit":{"frame":1}})",
        R"({"version":2,"initial_cursor_position":[1,2,3],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":-1}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":55296}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":57343}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":1114112}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":4294967296}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":2.5}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"text","codepoint":"a"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"key","key":"unknown","action":"press"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"key","key":"w","action":"repeat"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"mouse_button","button":"button6","action":"press"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"mouse_move","position":[1]}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"mouse_scroll","offset":[0,1e300]}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":1,"type":"mouse_move","position":[1,2],"extra":true}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"frame":2,"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":2,"input":[{"time_seconds":0,"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":2,"presentation":"hidden","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"video":{"path":"a.mp4"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[63,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mkv"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","extra":true},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","codec":"vp9"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","codec":1},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","device":"tpu"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","device":1},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","codec":"mpeg4","device":"gpu"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","compression":-1},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","compression":11},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","compression":"3"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","include_ui":"yes"},"exit":{"frame":1}})",
        R"({"version":2,"presentation":"offscreen","size":[64,48],"clock":{"mode":"fixed","fps":50},"video":{"path":"a.mp4","log_ffmpeg":"yes"},"exit":{"frame":1}})",
        R"({"version":2,"exit":{}})"};
    for (size_t index = 0; index != invalid_documents.size(); ++index)
    {
        const std::filesystem::path path = root / ("invalid_" + std::to_string(index) + ".json");
        Write(path, invalid_documents[index]);
        EnsureThrows(
            [&] { (void)klvk::LoadRunConfig(path, path.parent_path()); },
            fmt::format("invalid document was accepted: {}", invalid_documents[index]));
    }
    std::filesystem::remove_all(root);
}

}  // namespace

int main()
{
    try
    {
        Run();
        fmt::println("diagnostic configuration tests passed");
        return 0;
    }
    catch (const std::exception& exception)
    {
        fmt::println(stderr, "{}", exception.what());
        return 1;
    }
}
