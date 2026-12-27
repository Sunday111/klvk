#include <fmt/core.h>

#include <array>
#include <chrono>
#include <filesystem>
#include <fstream>
#include <stdexcept>
#include <string>
#include <string_view>
#include <variant>

#include "klvk/diagnostics/diagnostic_run_config.hpp"
#include "klvk/integral_aliases.hpp"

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
            "version": 1,
            "presentation": "offscreen",
            "framebuffer_size": [64, 48],
            "clock": {"mode": "fixed", "step_ns": 16666667},
            "input": [{"time_ns": 1, "type": "key", "key": "w", "action": "press"}],
            "captures": [{"time_ns": 250000000, "path": "captures/exact.ppm"}],
            "exit": {"time_ns": 1000000000}
        })");
    const klvk::DiagnosticRunConfig config = klvk::LoadDiagnosticRunConfig(path, path.parent_path());
    Ensure(config.clock.fixed_step_ns == 16'666'667, "clock.step_ns was not parsed exactly");
    Ensure(config.input.front().time_ns == 1, "a one-nanosecond input trigger was not preserved");
    Ensure(config.captures.front().time_ns == 250'000'000, "capture time_ns was not parsed exactly");
    Ensure(config.exit.time_ns == 1'000'000'000, "exit time_ns was not parsed exactly");

    // The seconds spelling must round to the very same integer.
    const std::filesystem::path seconds_path = root / "seconds.json";
    Write(
        seconds_path,
        R"({
            "version": 1,
            "framebuffer_size": [64, 48],
            "captures": [{"time_seconds": 0.25, "path": "captures/exact.ppm"}],
            "exit": {"after_last_capture": true}
        })");
    const klvk::DiagnosticRunConfig seconds = klvk::LoadDiagnosticRunConfig(seconds_path, seconds_path.parent_path());
    Ensure(
        seconds.captures.front().time_ns == config.captures.front().time_ns,
        "the seconds and nanosecond spellings disagree");

    constexpr std::array<std::string_view, 12> invalid_documents{
        // Both spellings on one trigger.
        R"({"version":1,"framebuffer_size":[64,48],"captures":[{"time_seconds":0.25,"time_ns":250000000,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":1,"exit":{"time_seconds":1,"time_ns":1000000000}})",
        // Both spellings on the clock, and a clock with neither.
        R"({"version":1,"clock":{"mode":"fixed","step_seconds":0.02,"step_ns":20000000},"exit":{"frame":1}})",
        R"({"version":1,"clock":{"mode":"fixed"},"exit":{"frame":1}})",
        // A nanosecond trigger must be a non-negative integer.
        R"({"version":1,"exit":{"time_ns":-1}})",
        R"({"version":1,"exit":{"time_ns":0.5}})",
        // Checkpoints need a framebuffer, a frame-based exit, and a positive period.
        R"({"version":1,"framebuffer_size":[64,48],"checkpoints":{"every_frames":10},"exit":{"time_ns":1}})",
        R"({"version":1,"checkpoints":{"every_frames":10},"exit":{"frame":100}})",
        R"({"version":1,"framebuffer_size":[64,48],"checkpoints":{"every_frames":0},"exit":{"frame":100}})",
        // A hash entry must sit on a multiple of the period and inside the run.
        R"({"version":1,"framebuffer_size":[64,48],"checkpoints":{"every_frames":10,"hashes":[{"frame":15,"hash":1}]},"exit":{"frame":100}})",
        R"({"version":1,"framebuffer_size":[64,48],"checkpoints":{"every_frames":10,"hashes":[{"frame":110,"hash":1}]},"exit":{"frame":100}})",
        R"({"version":1,"framebuffer_size":[64,48],"checkpoints":{"every_frames":10,"hashes":[{"frame":10,"hash":1},{"frame":10,"hash":2}]},"exit":{"frame":100}})"};
    for (size_t index = 0; index != invalid_documents.size(); ++index)
    {
        const std::filesystem::path invalid = root / ("invalid_ns_" + std::to_string(index) + ".json");
        Write(invalid, invalid_documents[index]);
        EnsureThrows(
            [&] { (void)klvk::LoadDiagnosticRunConfig(invalid, invalid.parent_path()); },
            "invalid nanosecond document was accepted");
    }
    std::filesystem::remove_all(root);
}

// The recorder writes configurations through DiagnosticRunConfigToJson and the
// replay reads them back through the parser. If the two vocabularies ever drift
// apart a recording stops replaying, so round-trip every field here.
void TestConfigSerializationRoundTrip()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_roundtrip_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);

    klvk::DiagnosticRunConfig original;
    original.presentation = klvk::DiagnosticPresentation::Offscreen;
    original.framebuffer_size = edt::Vec2<u32>{640, 480};
    original.initial_cursor_position = edt::Vec2f{123.5f, -7.25f};
    original.clock.fixed_step_ns = 16'666'667;
    original.input = {
        {.frame = 1, .time_ns = std::nullopt, .event = klvk::DiagnosticMouseMoveInput{.position = {12.5f, 34.25f}}},
        {.frame = 2,
         .time_ns = std::nullopt,
         .event =
             klvk::DiagnosticMouseButtonInput{
                 .button = klvk::MouseButton::Button5,
                 .action = klvk::InputAction::Press}},
        {.frame = 3, .time_ns = std::nullopt, .event = klvk::DiagnosticMouseScrollInput{.offset = {-1.5f, 2.f}}},
        {.frame = 4,
         .time_ns = std::nullopt,
         .event = klvk::DiagnosticKeyInput{.key = klvk::Key::LeftCtrl, .action = klvk::InputAction::Release}},
        {.frame = 4, .time_ns = std::nullopt, .event = klvk::DiagnosticTextInput{.codepoint = 0x1F642}}};
    original.captures = {{.frame = 5, .time_ns = std::nullopt, .path = "captures/a.ppm", .include_ui = false}};
    // A dismissed dialog is a recorded answer too, so both shapes go through.
    original.dialogs = {{.frame = 3, .answer = "presets/chosen.json"}, {.frame = 9, .answer = std::nullopt}};
    original.video = klvk::DiagnosticVideoConfig{
        .path = "captures/a.mp4",
        .encoding = klvk::DiagnosticVideoEncoding::H264,
        .encoding_device = klvk::DiagnosticVideoEncodingDevice::Cpu,
        .compression_level = 7,
        .include_ui = false,
        .log_ffmpeg = false};
    original.checkpoints = klvk::DiagnosticCheckpointConfig{
        .every_frames = 6,
        .include_ui = false,
        .expected = {{.frame = 6, .hash = 11'400'714'819'323'198'485ULL}, {.frame = 12, .hash = 1}}};
    original.exit.frame = 42;
    original.application = nlohmann::json{{"seed", 7}};

    const std::filesystem::path path = root / "roundtrip.json";
    Write(path, klvk::DiagnosticRunConfigToJson(original).dump(2));
    const klvk::DiagnosticRunConfig parsed = klvk::LoadDiagnosticRunConfig(path, path.parent_path());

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
    klvk::DiagnosticRunConfig timed;
    timed.framebuffer_size = edt::Vec2<u32>{64, 48};
    timed.input = {
        {.frame = std::nullopt,
         .time_ns = 250'000'001,
         .event = klvk::DiagnosticKeyInput{.key = klvk::Key::W, .action = klvk::InputAction::Press}}};
    timed.exit.time_ns = 1'000'000'001;

    const std::filesystem::path timed_path = root / "timed.json";
    Write(timed_path, klvk::DiagnosticRunConfigToJson(timed).dump(2));
    const klvk::DiagnosticRunConfig parsed_timed = klvk::LoadDiagnosticRunConfig(timed_path, timed_path.parent_path());
    Ensure(parsed_timed.input.size() == 1, "timed input did not survive the round trip");
    Ensure(parsed_timed.input[0].time_ns == 250'000'001, "an exact input nanosecond did not survive");
    Ensure(parsed_timed.exit.time_ns == 1'000'000'001, "an exact exit nanosecond did not survive");

    std::filesystem::remove_all(root);
}

void TestCommandLineParsing()
{
    using klvk::ParseDiagnosticCommandLine;
    const auto parse = [](std::initializer_list<std::string_view> arguments)
    {
        const std::vector<std::string_view> storage(arguments);
        return ParseDiagnosticCommandLine(storage);
    };

    const auto separated = parse({"--klvk-diagnostics", "a.json", "--klvk-record-input", "b.json"});
    Ensure(separated.config_path == std::filesystem::path("a.json"), "separated config path was not parsed");
    Ensure(separated.input_record_path == std::filesystem::path("b.json"), "separated record path was not parsed");

    const auto joined = parse({"--klvk-record-input=b.json", "--klvk-diagnostics=a.json"});
    Ensure(joined.config_path == std::filesystem::path("a.json"), "joined config path was not parsed");
    Ensure(joined.input_record_path == std::filesystem::path("b.json"), "joined record path was not parsed");

    // Recording without replaying is the ordinary case: an interactive session.
    const auto record_only = parse({"--seed", "7", "--klvk-record-input", "b.json"});
    Ensure(!record_only.config_path.has_value(), "a config path appeared without the option");
    Ensure(record_only.input_record_path == std::filesystem::path("b.json"), "record path was not parsed alone");

    const auto none = parse({"--seed", "7"});
    Ensure(!none.config_path.has_value() && !none.input_record_path.has_value(), "application arguments were consumed");

    // The presentation override lets one recording replay offscreen in CI and in
    // a window while debugging, without editing the file.
    const auto visible = parse({"--klvk-diagnostics", "a.json", "--klvk-presentation", "visible"});
    Ensure(visible.presentation == klvk::DiagnosticPresentation::Visible, "presentation override was not parsed");
    const auto offscreen = parse({"--klvk-presentation=offscreen"});
    Ensure(offscreen.presentation == klvk::DiagnosticPresentation::Offscreen, "joined presentation was not parsed");
    Ensure(!none.presentation.has_value(), "a presentation appeared without the option");
    EnsureThrows([&] { (void)parse({"--klvk-presentation", "windowed"}); }, "an unknown presentation was accepted");
    EnsureThrows(
        [&] { (void)parse({"--klvk-presentation", "visible", "--klvk-presentation", "hidden"}); },
        "a repeated presentation was accepted");

    const auto bless = parse({"--klvk-diagnostics", "a.json", "--klvk-write-checkpoints", "b.json"});
    Ensure(bless.write_checkpoints_path == std::filesystem::path("b.json"), "checkpoint output was not parsed");
    Ensure(!none.write_checkpoints_path.has_value(), "a checkpoint output appeared without the option");

    EnsureThrows([&] { (void)parse({"--klvk-unknown", "x"}); }, "an unknown klvk option was accepted");
    EnsureThrows([&] { (void)parse({"--klvk-record-input"}); }, "a missing option value was accepted");
    EnsureThrows([&] { (void)parse({"--klvk-record-input="}); }, "an empty option value was accepted");
    EnsureThrows(
        [&] { (void)parse({"--klvk-record-input", "a", "--klvk-record-input", "b"}); },
        "a repeated option was accepted");
}

void TestVisibleReplayWithoutExit()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() / ("klvk_live_replay_" + std::to_string(nonce) + ".json");
    nlohmann::json document = {
        {"version", 1},
        {"presentation", "visible"},
        {"clock", {{"mode", "recorded"}, {"frame_durations_ns", {10, 20}}}}};
    const auto load = [&](const nlohmann::json& value)
    {
        Write(path, value.dump());
        return klvk::LoadDiagnosticRunConfig(path, path.parent_path());
    };
    auto config = load(document);
    Ensure(config.ResumesLiveAfterReplay(), "visible replay without exit did not enable live continuation");
    const auto round_trip = klvk::DiagnosticRunConfigToJson(config);
    Ensure(!round_trip.contains("exit"), "serialization invented an exit condition");
    Ensure(load(round_trip).ResumesLiveAfterReplay(), "live continuation did not round-trip");
    for (const auto& exit : std::vector<nlohmann::json>{{{"frame", 5}}, {{"time_ns", 60}}})
    {
        auto with_exit = document;
        with_exit["exit"] = exit;
        Ensure(!load(with_exit).ResumesLiveAfterReplay(), "recording end overrode an explicit exit condition");
    }
    auto after_capture = document;
    after_capture["framebuffer_size"] = {64, 48};
    after_capture["captures"] = {{{"frame", 5}, {"path", "end.ppm"}}};
    after_capture["exit"] = {{"after_last_capture", true}};
    Ensure(!load(after_capture).ResumesLiveAfterReplay(), "recording end overrode capture-based exit");
    Write(path, document.dump());
    EnsureThrows(
        [&] { (void)klvk::LoadDiagnosticRunConfig(path, path.parent_path(), klvk::DiagnosticPresentation::Hidden); },
        "a headless presentation override bypassed the required exit");
    auto offscreen = document;
    offscreen["presentation"] = "offscreen";
    Write(path, offscreen.dump());
    Ensure(
        klvk::LoadDiagnosticRunConfig(path, path.parent_path(), klvk::DiagnosticPresentation::Visible)
            .ResumesLiveAfterReplay(),
        "visible presentation override was validated after the original presentation");
    auto invalid = document;
    invalid["exit"] = nlohmann::json::object();
    EnsureThrows([&] { (void)load(invalid); }, "empty exit was accepted");
    auto fixed = document;
    fixed["clock"] = {{"mode", "fixed"}, {"step_ns", 16'666'667}};
    const auto fixed_config = load(fixed);
    Ensure(!fixed_config.HasExitCondition() && !fixed_config.ResumesLiveAfterReplay(), "unexpected fixed-clock exit");
    Ensure(load(klvk::DiagnosticRunConfigToJson(fixed_config)).clock.fixed_step_ns == 16'666'667, "fixed step lost");
    for (const auto* presentation : {"hidden", "offscreen"})
    {
        invalid = document;
        invalid["presentation"] = presentation;
        invalid["framebuffer_size"] = {64, 48};
        EnsureThrows([&] { (void)load(invalid); }, "headless replay without exit was accepted");
        invalid["clock"] = fixed["clock"];
        EnsureThrows([&] { (void)load(invalid); }, "headless fixed clock without exit was accepted");
    }
    invalid = document;
    invalid.erase("clock");
    EnsureThrows([&] { (void)load(invalid); }, "visible run without a clock or exit was accepted");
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
    TestCommandLineParsing();
    TestExactNanosecondTimes();
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_config_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);
    const std::filesystem::path valid_path = root / "valid.json";
    Write(
        valid_path,
        R"({
            "version": 1,
            "presentation": "hidden",
            "framebuffer_size": [320, 240],
            "initial_cursor_position": [100, 40],
            "clock": {"mode": "fixed", "step_seconds": 0.0166666667},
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
    const klvk::DiagnosticRunConfig config = klvk::LoadDiagnosticRunConfig(valid_path, valid_path.parent_path());
    Ensure(config.presentation == klvk::DiagnosticPresentation::Hidden, "presentation was not parsed");
    Ensure(config.framebuffer_size == edt::Vec2<u32>{320, 240}, "framebuffer size was not parsed");
    Ensure(config.clock.fixed_step_ns.has_value(), "fixed clock was not parsed");
    Ensure(config.input.size() == 6, "input events were not parsed");
    const auto& mouse_move = std::get<klvk::DiagnosticMouseMoveInput>(config.input[0].event);
    Ensure(mouse_move.position == edt::Vec2f{123.5f, 45.25f}, "mouse position was not parsed");
    const auto& mouse_press = std::get<klvk::DiagnosticMouseButtonInput>(config.input[1].event);
    Ensure(
        mouse_press.button == klvk::MouseButton::Left && mouse_press.action == klvk::InputAction::Press,
        "mouse button press was not parsed");
    const auto& mouse_release = std::get<klvk::DiagnosticMouseButtonInput>(config.input[2].event);
    Ensure(
        mouse_release.button == klvk::MouseButton::Button5 && mouse_release.action == klvk::InputAction::Release,
        "mouse button release was not parsed");
    const auto& mouse_scroll = std::get<klvk::DiagnosticMouseScrollInput>(config.input[3].event);
    Ensure(mouse_scroll.offset == edt::Vec2f{-1.5f, 2.f}, "mouse scroll was not parsed");
    const auto& ctrl_press = std::get<klvk::DiagnosticKeyInput>(config.input[4].event);
    Ensure(
        ctrl_press.key == klvk::Key::LeftCtrl && ctrl_press.action == klvk::InputAction::Press,
        "modifier key press was not parsed");
    const auto& key_release = std::get<klvk::DiagnosticKeyInput>(config.input[5].event);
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
            "version": 1,
            "presentation": "offscreen",
            "framebuffer_size": [64, 48],
            "clock": {"mode": "fixed", "step_seconds": 0.02},
            "video": {
                "path": "captures/run.mp4",
                "encoding": "mpeg4",
                "encoding_device": "cpu",
                "compression_level": 7,
                "include_ui": false,
                "log_ffmpeg": true
            },
            "exit": {"frame": 1}
        })");
    const klvk::DiagnosticRunConfig offscreen =
        klvk::LoadDiagnosticRunConfig(offscreen_path, offscreen_path.parent_path());
    Ensure(offscreen.presentation == klvk::DiagnosticPresentation::Offscreen, "offscreen presentation was not parsed");
    Ensure(offscreen.video.has_value(), "video capture was not parsed");
    Ensure(offscreen.video->path == root / "captures/run.mp4", "video path was not resolved");
    Ensure(offscreen.video->encoding == klvk::DiagnosticVideoEncoding::Mpeg4, "video encoding was not parsed");
    Ensure(
        offscreen.video->encoding_device == klvk::DiagnosticVideoEncodingDevice::Cpu,
        "video encoding device was not parsed");
    Ensure(offscreen.video->compression_level == 7, "video compression level was not parsed");
    Ensure(!offscreen.video->include_ui, "video include_ui was not parsed");
    Ensure(offscreen.video->log_ffmpeg, "video log_ffmpeg was not parsed");

    const std::filesystem::path gpu_video_path = root / "gpu_video.json";
    Write(
        gpu_video_path,
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"gpu.mp4","encoding":"h264","encoding_device":"gpu"},"exit":{"frame":1}})");
    const klvk::DiagnosticRunConfig gpu_video =
        klvk::LoadDiagnosticRunConfig(gpu_video_path, gpu_video_path.parent_path());
    Ensure(
        gpu_video.video.has_value() && gpu_video.video->encoding == klvk::DiagnosticVideoEncoding::H264,
        "H.264 video encoding was not parsed");
    Ensure(
        gpu_video.video->encoding_device == klvk::DiagnosticVideoEncodingDevice::Gpu,
        "GPU video encoding device was not parsed");

    const std::filesystem::path default_video_path = root / "default_video.json";
    Write(
        default_video_path,
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"default.mp4"},"exit":{"frame":1}})");
    const klvk::DiagnosticRunConfig default_video =
        klvk::LoadDiagnosticRunConfig(default_video_path, default_video_path.parent_path());
    Ensure(
        default_video.video.has_value() && default_video.video->log_ffmpeg,
        "video logging is not enabled by default");
    Ensure(
        default_video.video->encoding == klvk::DiagnosticVideoEncoding::Av1,
        "AV1 is not the default video encoding");
    Ensure(
        default_video.video->encoding_device == klvk::DiagnosticVideoEncodingDevice::Cpu,
        "CPU is not the default video encoding device");
    Ensure(default_video.video->compression_level == 3, "the default video compression level is not 3");

    const std::filesystem::path quiet_video_path = root / "quiet_video.json";
    Write(
        quiet_video_path,
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"quiet.mp4","log_ffmpeg":false},"exit":{"frame":1}})");
    const klvk::DiagnosticRunConfig quiet_video =
        klvk::LoadDiagnosticRunConfig(quiet_video_path, quiet_video_path.parent_path());
    Ensure(quiet_video.video.has_value() && !quiet_video.video->log_ffmpeg, "video logging could not be disabled");

    const std::array arguments{
        std::string_view{"--application-option"},
        std::string_view{"value"},
        std::string_view{"--klvk-diagnostics"},
        std::string_view{valid_path.native()}};
    Ensure(
        klvk::LoadDiagnosticRunConfigFromArguments(arguments, root).has_value(),
        "diagnostic command-line option was not found");
    Ensure(
        !klvk::LoadDiagnosticRunConfigFromArguments(std::span{arguments}.first(2), root).has_value(),
        "application arguments were incorrectly treated as diagnostic arguments");

    for (std::string_view event :
         {R"({"type":"mouse_move","position":[1,2]})",
          R"({"type":"mouse_button","button":"left","action":"press"})",
          R"({"type":"mouse_scroll","offset":[0,1]})"})
    {
        auto input = nlohmann::json::parse(event);
        input["frame"] = 1;
        nlohmann::json document = {{"version", 1}, {"input", {input}}, {"exit", {{"frame", 1}}}};
        Write(valid_path, document.dump());
        bool rejected = false;
        try
        {
            (void)klvk::LoadDiagnosticRunConfig(valid_path, root);
        }
        catch (const std::exception& error)
        {
            rejected = std::string_view{error.what()}.find("initial_cursor_position") != std::string_view::npos;
        }
        Ensure(rejected, "mouse replay without an initial cursor position was not clearly rejected");
        document["initial_cursor_position"] = {0, 0};
        Write(valid_path, document.dump());
        Ensure(
            klvk::LoadDiagnosticRunConfig(valid_path, root).input.size() == 1,
            "mouse replay with an initial cursor position was not accepted");
    }

    const std::array invalid_documents{
        R"({"version":1,"framebuffer_size":[1,1],"captures":[{"frame":1,"time_seconds":0,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":1,"captures":[{"frame":1,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":1,"framebuffer_size":[1,1],"captures":[{"frame":1,"path":"a.ppm"},{"frame":2,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":1,"unknown":true,"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","exit":{"frame":1}})",
        R"({"version":1,"presentation":"invalid","exit":{"frame":1}})",
        R"({"version":1,"version":1,"exit":{"frame":1}})",
        R"({"version":18446744073709551615,"exit":{"frame":1}})",
        R"({"version":1,"clock":{"mode":"fixed","step_seconds":1e-300},"exit":{"frame":1}})",
        R"({"version":1,"clock":{"mode":"fixed","step_seconds":1e300},"exit":{"frame":1}})",
        R"({"version":1,"framebuffer_size":[2147483647,2147483647],"captures":[{"frame":1,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":1,"framebuffer_size":[1,1],"captures":[{"frame":0,"path":"a.ppm"}],"exit":{"after_last_capture":true}})",
        R"({"version":1,"input":{},"exit":{"frame":1}})",
        R"({"version":1,"input":[{"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"time_seconds":0,"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"unknown"}],"exit":{"frame":1}})",
        R"({"version":1,"initial_cursor_position":[1],"exit":{"frame":1}})",
        R"({"version":1,"initial_cursor_position":[1,"x"],"exit":{"frame":1}})",
        R"({"version":1,"initial_cursor_position":[1,2,3],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":-1}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":55296}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":57343}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":1114112}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":4294967296}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":2.5}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"text","codepoint":"a"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"key","key":"unknown","action":"press"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"key","key":"w","action":"repeat"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"mouse_button","button":"button6","action":"press"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"mouse_move","position":[1]}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"mouse_scroll","offset":[0,1e300]}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":1,"type":"mouse_move","position":[1,2],"extra":true}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"frame":2,"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":1,"input":[{"time_seconds":0,"type":"key","key":"w","action":"press"}],"exit":{"frame":1}})",
        R"({"version":1,"presentation":"hidden","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"video":{"path":"a.mp4"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[63,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mkv"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","extra":true},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","encoding":"vp9"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","encoding":1},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","encoding_device":"tpu"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","encoding_device":1},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","encoding":"mpeg4","encoding_device":"gpu"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","compression_level":-1},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","compression_level":11},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","compression_level":"3"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","include_ui":"yes"},"exit":{"frame":1}})",
        R"({"version":1,"presentation":"offscreen","framebuffer_size":[64,48],"clock":{"mode":"fixed","step_seconds":0.02},"video":{"path":"a.mp4","log_ffmpeg":"yes"},"exit":{"frame":1}})",
        R"({"version":1,"exit":{}})"};
    for (size_t index = 0; index != invalid_documents.size(); ++index)
    {
        const std::filesystem::path path = root / ("invalid_" + std::to_string(index) + ".json");
        Write(path, invalid_documents[index]);
        EnsureThrows(
            [&] { (void)klvk::LoadDiagnosticRunConfig(path, path.parent_path()); },
            "invalid document was accepted");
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
