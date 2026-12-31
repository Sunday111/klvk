#include <GLFW/glfw3.h>
#include <backends/imgui_impl_glfw.h>
#include <fmt/core.h>
#include <imgui.h>

extern "C"
{
#include <libavformat/avformat.h>
}

#include <algorithm>
#include <array>
#include <bit>
#include <chrono>
#include <cmath>
#include <cstddef>
#include <filesystem>
#include <limits>
#include <memory>
#include <stdexcept>
#include <string>
#include <string_view>
#include <vector>

#include "application_frame_clock.hpp"
#include "application_imgui.hpp"
#include "diagnostic_test_support.hpp"
#include "diagnostics/diagnostic_replay_scheduler.hpp"
#include "diagnostics/diagnostic_video_recorder.hpp"
#include "diagnostics/input_recorder.hpp"
#include "edt/functional/on_scope_leave.hpp"
#include "klvk/events/application_events.hpp"
#include "klvk/events/event_listener.hpp"
#include "klvk/filesystem/filesystem.hpp"

namespace
{

using klvk::tests::Ensure;
using klvk::tests::EnsureThrows;

std::vector<std::filesystem::path> Paths(const klvk::DiagnosticCaptureBatch& batch)
{
    std::vector<std::filesystem::path> paths;
    for (const auto& output : batch.outputs) paths.push_back(output.path);
    return paths;
}

class QuitObserver
{
public:
    explicit QuitObserver(klvk::events::EventManager& events)
    {
        listener_ = klvk::events::EventListener<klvk::events::OnApplicationQuitRequested>::PtrFromFunctions(
            [this](const klvk::events::OnApplicationQuitRequested&) { ++count_; });
        subscription_ = events.AddEventListener(*listener_);
    }

    [[nodiscard]] size_t GetCount() const noexcept { return count_; }

private:
    std::unique_ptr<klvk::events::IEventListener> listener_;
    klvk::events::EventSubscription subscription_;
    size_t count_ = 0;
};

void TestFramePhasesAndCompletion()
{
    klvk::events::EventManager events;
    QuitObserver quit(events);
    klvk::RunConfig config;
    config.input = {{
        .frame = 1,
        .time_ns = std::nullopt,
        .event = klvk::KeyInput{.key = klvk::Key::W, .action = klvk::InputAction::Press},
    }};
    config.captures = {
        {.frame = 1, .time_ns = std::nullopt, .path = "before_ui.ppm", .include_ui = false},
        {.frame = 2, .time_ns = std::nullopt, .path = "after_ui.ppm", .include_ui = true}};
    config.dialogs = {{.frame = 1, .answer = "chosen.json"}, {.frame = 2, .answer = std::nullopt}};
    config.exit.frame = 3;

    std::vector<klvk::InputEvent> applied;
    klvk::DiagnosticReplayScheduler replay(
        config,
        events,
        [&](const klvk::InputEvent& input) { applied.push_back(input); });

    replay.AdvanceInput(1, klvk::TimerDuration::zero());
    Ensure(applied == std::vector{config.input.front().event}, "frame input was not applied before capture scheduling");
    Ensure(!replay.HasCaptureDue(false), "capture became due during the input phase");

    replay.Advance(1, klvk::TimerDuration::zero());
    Ensure(replay.HasCaptureDue(false), "before-UI capture did not become due");
    Ensure(!replay.HasCaptureDue(true), "after-UI capture became due too early");
    const klvk::DiagnosticCaptureBatch before_ui = replay.GetCaptureBatch(false);
    Ensure(Paths(before_ui) == std::vector<std::filesystem::path>{"before_ui.ppm"}, "wrong before-UI batch");
    EnsureThrows([&] { replay.EnsureComplete(); }, "an incomplete replay was accepted");
    replay.MarkCaptured(before_ui);

    replay.Advance(2, klvk::TimerDuration::zero());
    const klvk::DiagnosticCaptureBatch after_ui = replay.GetCaptureBatch(true);
    Ensure(Paths(after_ui) == std::vector<std::filesystem::path>{"after_ui.ppm"}, "wrong after-UI batch");
    replay.MarkCaptured(after_ui);

    Ensure(replay.AnswersDialogs(), "recorded dialog answers were not exposed");
    Ensure(replay.TakeDialogAnswer() == std::filesystem::path("chosen.json"), "wrong recorded dialog answer");
    Ensure(!replay.TakeDialogAnswer().has_value(), "dismissed dialog gained an answer");
    EnsureThrows([&] { (void)replay.TakeDialogAnswer(); }, "dialog exhaustion was not detected");

    replay.Advance(3, klvk::TimerDuration::zero());
    Ensure(quit.GetCount() == 1, "frame exit did not request application shutdown");
    replay.EnsureComplete();
}

void TestTimeCatchUpAndAfterLastCapture()
{
    klvk::events::EventManager events;
    QuitObserver quit(events);
    klvk::RunConfig config;
    config.input = {
        {.frame = std::nullopt,
         .time_ns = 5,
         .event = klvk::KeyInput{.key = klvk::Key::A, .action = klvk::InputAction::Press}},
        {.frame = std::nullopt,
         .time_ns = 10,
         .event = klvk::KeyInput{.key = klvk::Key::B, .action = klvk::InputAction::Press}},
        {.frame = std::nullopt,
         .time_ns = 10,
         .event = klvk::KeyInput{.key = klvk::Key::C, .action = klvk::InputAction::Press}}};
    config.captures = {
        {.frame = std::nullopt, .time_ns = 5, .path = "first.ppm", .include_ui = false},
        {.frame = std::nullopt, .time_ns = 10, .path = "second.ppm", .include_ui = false}};
    config.exit.after_last_capture = true;

    std::vector<klvk::InputEvent> applied;
    klvk::DiagnosticReplayScheduler replay(
        config,
        events,
        [&](const klvk::InputEvent& input) { applied.push_back(input); });

    replay.AdvanceInput(1, klvk::TimerDuration{10});
    Ensure(
        applied == std::vector{config.input[0].event, config.input[1].event, config.input[2].event},
        "time catch-up changed input ordering");
    replay.Advance(1, klvk::TimerDuration{10});
    Ensure(quit.GetCount() == 1, "after-last-capture did not request shutdown after all triggers");
    const klvk::DiagnosticCaptureBatch batch = replay.GetCaptureBatch(false);
    Ensure(
        Paths(batch) == std::vector<std::filesystem::path>{"first.ppm", "second.ppm"},
        "time catch-up changed capture ordering");
    replay.MarkCaptured(batch);

    replay.AdvanceInput(2, klvk::TimerDuration{20});
    replay.Advance(2, klvk::TimerDuration{20});
    Ensure(applied.size() == 3 && quit.GetCount() == 1, "one-shot replay work ran more than once");
    replay.EnsureComplete();
}

void TestCheckpointCapturePlan()
{
    klvk::events::EventManager events;
    klvk::RunConfig config;
    config.captures = {{.frame = 2, .time_ns = std::nullopt, .path = "frame.ppm", .include_ui = false}};
    config.checkpoints = klvk::CheckpointConfig{.every_frames = 2, .include_ui = false, .expected = {}};
    config.exit.frame = 5;

    klvk::DiagnosticReplayScheduler replay(config, events, [](const klvk::InputEvent&) {});
    replay.Advance(2, klvk::TimerDuration::zero());
    const klvk::DiagnosticCaptureBatch frame_two = replay.GetCaptureBatch(false);
    Ensure(frame_two.capture_indices.size() == 2, "coincident capture and checkpoint were not coalesced");
    Ensure(Paths(frame_two) == std::vector<std::filesystem::path>{"frame.ppm"}, "checkpoint gained an output path");
    Ensure(frame_two.checkpoint_frame == 2, "wrong first checkpoint frame");
    replay.MarkCaptured(frame_two);

    replay.Advance(4, klvk::TimerDuration::zero());
    const klvk::DiagnosticCaptureBatch frame_four = replay.GetCaptureBatch(false);
    Ensure(Paths(frame_four).empty() && frame_four.checkpoint_frame == 4, "wrong second checkpoint batch");
    replay.MarkCaptured(frame_four);
    replay.EnsureComplete();
}

void TestCaptureBatchStateTransitions()
{
    klvk::events::EventManager events;
    klvk::RunConfig config;
    config.captures = {
        {.frame = 1, .time_ns = std::nullopt, .path = "first.ppm", .include_ui = false},
        {.frame = 2, .time_ns = std::nullopt, .path = "second.ppm", .include_ui = false}};
    config.exit.frame = 3;

    klvk::DiagnosticReplayScheduler replay(config, events, [](const klvk::InputEvent&) {});
    replay.Advance(1, klvk::TimerDuration::zero());
    const klvk::DiagnosticCaptureBatch stale = replay.GetCaptureBatch(false);
    replay.Advance(2, klvk::TimerDuration::zero());
    EnsureThrows([&] { replay.MarkCaptured(stale); }, "a stale capture batch was accepted");

    const klvk::DiagnosticCaptureBatch current = replay.GetCaptureBatch(false);
    Ensure(
        Paths(current) == std::vector<std::filesystem::path>{"first.ppm", "second.ppm"},
        "the current capture batch lost queued work");
    replay.MarkCaptured(current);
    Ensure(!replay.HasCaptureDue(false), "a recorded capture remained queued");
    EnsureThrows([&] { replay.MarkCaptured(current); }, "a capture batch was recorded twice");
    replay.EnsureComplete();
}

void TestDisabledVideoRecording()
{
    const klvk::RunConfig config;
    klvk::DiagnosticVideoRecorder recorder(config);
    Ensure(!recorder.NeedsFrame(false) && !recorder.NeedsFrame(true), "an unconfigured video requested frames");
    Ensure(!recorder.ReserveFrame(false).has_value(), "an unconfigured video reserved a frame");
    Ensure(!recorder.ReserveFrame(true).has_value(), "an unconfigured video reserved an after-UI frame");
    recorder.Finish();
    EnsureThrows([&] { recorder.WriteFrame({}, false, 0); }, "an unconfigured video recorder accepted pixel data");
}

void TestVideoRecording()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_video_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);
    auto cleanup = edt::OnScopeLeave([&] { std::filesystem::remove_all(root); });

    const std::array<std::string_view, 14> arguments{
        "--klvk",
        "run",
        "--size",
        "4x4",
        "--fps",
        "60",
        "--frames",
        "3",
        "--video",
        "recording.mp4",
        "--codec",
        "mpeg4",
        "--video-ui",
        "off"};
    auto config = klvk::ParseRunArguments(arguments, root).config.value();
    Ensure(
        config.presentation == klvk::Presentation::Offscreen && config.exit.frame == 3 &&
            config.framebuffer_size == edt::Vec2<u32>{4, 4} && config.video.has_value(),
        "invalid direct video configuration");
    config.video->log_ffmpeg = false;
    klvk::DiagnosticVideoRecorder recorder(config);
    Ensure(recorder.NeedsFrame(false), "configured video stage was not requested");
    Ensure(!recorder.NeedsFrame(true), "video requested the wrong UI stage");
    for (u64 frame_index = 0; frame_index != 3; ++frame_index)
    {
        const std::optional<u64> reserved = recorder.ReserveFrame(false);
        Ensure(reserved == frame_index, "video frame sequence was not contiguous");
        std::vector<std::byte> pixels(4 * 4 * 4, static_cast<std::byte>(frame_index * 40));
        for (size_t pixel = 0; pixel != 16; ++pixel) pixels[pixel * 4 + 3] = std::byte{255};
        recorder.WriteFrame(std::move(pixels), false, *reserved);
    }
    recorder.Finish();
    recorder.Finish();

    AVFormatContext* format = nullptr;
    Ensure(
        avformat_open_input(&format, config.video->path.string().c_str(), nullptr, nullptr) >= 0,
        "recorded video could not be opened");
    auto close_format = edt::OnScopeLeave([&] { avformat_close_input(&format); });
    Ensure(avformat_find_stream_info(format, nullptr) >= 0, "recorded video stream could not be inspected");

    int video_stream = -1;
    for (unsigned int index = 0; index != format->nb_streams; ++index)
    {
        if (format->streams[index]->codecpar->codec_type == AVMEDIA_TYPE_VIDEO)
        {
            video_stream = static_cast<int>(index);
            break;
        }
    }
    Ensure(video_stream >= 0, "recorded file has no video stream");
    const auto& stream = *format->streams[static_cast<size_t>(video_stream)];
    const AVCodecParameters& parameters = *stream.codecpar;
    Ensure(parameters.codec_id == AV_CODEC_ID_MPEG4, "recorded video uses the wrong codec");
    Ensure(parameters.width == 4 && parameters.height == 4, "recorded video has the wrong dimensions");

    AVPacket* packet = av_packet_alloc();
    Ensure(packet != nullptr, "FFmpeg packet allocation failed");
    auto free_packet = edt::OnScopeLeave([&] { av_packet_free(&packet); });
    size_t frame_packets = 0;
    while (av_read_frame(format, packet) >= 0)
    {
        if (packet->stream_index == video_stream)
        {
            const auto timestamp = av_rescale_q(packet->pts, stream.time_base, AVRational{1, 1'000'000'000});
            Ensure(
                timestamp == static_cast<i64>(frame_packets) * 16'666'667,
                "video timestamps drifted from the fixed clock");
            ++frame_packets;
        }
        av_packet_unref(packet);
    }
    Ensure(frame_packets == 3, "recorded video has the wrong frame count");

    const std::array<std::string_view, 11>
        automatic{"--klvk", "run", "--size", "4x4", "--fps", "60", "--frames", "1", "--video", "--codec", "mpeg4"};
    const auto run = klvk::ParseRunArguments(automatic, root);
    const auto& occupied = run.config->video->path;
    Ensure(occupied.parent_path() == root, "direct video was not executable-relative");
    klvk::DiagnosticVideoRecorder other(*run.config);
    const auto index = other.ReserveFrame(true);
    Ensure(index.has_value(), "automatic video did not reserve a frame");
    other.WriteFrame(std::vector<std::byte>(4 * 4 * 4), true, *index);
    klvk::Filesystem::WriteFile(occupied, klvk::AsBytes("already here"));
    other.Finish();
    Ensure(klvk::Filesystem::ReadTextFile(occupied) == "already here", "video overwrote a concurrent output");
    size_t renamed = 0;
    for (const auto& item : std::filesystem::directory_iterator(root))
    {
        if (item.path() == occupied || item.path() == config.video->path) continue;
        Ensure(
            item.path().filename().string().starts_with("replay_") && item.path().extension() == ".mp4" &&
                item.file_size() > 0,
            "unexpected output after a collision");
        ++renamed;
    }
    Ensure(renamed == 1, "automatic video did not retry a collision exactly once");
}

void TestDiagnosticOutputWrites()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const std::filesystem::path root =
        std::filesystem::temp_directory_path() / ("klvk_diagnostic_output_test_" + std::to_string(nonce));
    std::filesystem::create_directories(root);
    auto cleanup = edt::OnScopeLeave([&] { std::filesystem::remove_all(root); });

    const std::filesystem::path path = root / "checkpoints.json";
    constexpr std::array<u8, 4> binary{0, 0xff, '\r', '\n'};
    klvk::Filesystem::WriteFile(path, binary);
    std::array<u8, 6> storage{1, 0, 0, 0, 0, 2};
    const auto destination = std::span{storage}.subspan(1, binary.size());
    klvk::Filesystem::ReadFile(path, destination);
    Ensure(std::ranges::equal(binary, destination), "binary file contents changed");
    Ensure(storage.front() == 1 && storage.back() == 2, "read overwrote adjacent bytes");
    EnsureThrows([&] { klvk::Filesystem::ReadFile(path, destination.first(3)); }, "short destination accepted");
    EnsureThrows([&] { klvk::Filesystem::ReadFile(path, storage); }, "long destination accepted");
    std::vector<u8> bytes{42};
    klvk::Filesystem::ReadFile(path, bytes);
    Ensure(std::ranges::equal(bytes, binary), "vector read did not replace the previous contents");
    EnsureThrows([&] { klvk::Filesystem::ReadFile(root / "missing.bin", bytes); }, "missing input file accepted");
    Ensure(std::ranges::equal(bytes, binary), "failed read changed the destination vector");
    klvk::Filesystem::WriteFile(path, {});
    klvk::Filesystem::ReadFile(path, bytes);
    Ensure(bytes.empty(), "reading an empty file did not clear the vector");
    klvk::Filesystem::ReadFile(path, {});
    Ensure(klvk::Filesystem::FileSize(path) == 0, "empty write did not truncate the file");

    klvk::Filesystem::WriteFile(path, klvk::AsBytes("previous checkpoint contents"));
    constexpr std::string_view contents = "{\"checkpoints\": []}";
    klvk::Filesystem::WriteFile(path, klvk::AsBytes(contents));
    const std::string written = klvk::Filesystem::ReadTextFile(path);
    Ensure(written == contents, "diagnostic output was not flushed or truncated");
    EnsureThrows(
        [&] { klvk::Filesystem::WriteFile(root / "missing" / "recording.json", klvk::AsBytes(contents)); },
        "an output open failure was ignored");

#if defined(__linux__)
    Ensure(std::filesystem::exists("/dev/full"), "the full-device fixture is unavailable");
    EnsureThrows(
        [&] { klvk::Filesystem::WriteFile("/dev/full", klvk::AsBytes(contents)); },
        "a buffered output failure during close was ignored");
    EnsureThrows(
        [] { klvk::Filesystem::WriteFile("/dev/full", klvk::AsBytes(std::string(16'384, 'x'))); },
        "a large output write failure was ignored");
#endif
}

void TestRecordingCompletion()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto root = std::filesystem::temp_directory_path() / ("klvk_session_" + std::to_string(nonce));
    std::filesystem::create_directories(root);
    auto cleanup = edt::OnScopeLeave([&] { std::filesystem::remove_all(root); });
    const auto path = root / "session.json";
    const auto answer = root / "chosen.json";
    klvk::events::EventManager events;
    klvk::DiagnosticInputRecorder recorder(path, events, edt::Vec2f{10.f, 12.f});
    recorder.RecordInitialUi("[Window][Controls]\nPos=10,20\n", true);
    recorder.BeginFrame(1);
    recorder.RecordDialog(answer, root);
    recorder.RecordDialog(std::nullopt, root);
    events.Emit(klvk::events::OnKey{.key = klvk::Key::W, .action = klvk::InputAction::Press});
    recorder.RecordFrameDuration(20'000'000, 0.02f);
    recorder.BeginFrame(2);

    const std::string marker = "occupied";
    klvk::Filesystem::WriteFile(path, klvk::AsBytes(marker));
    recorder.Write({320, 240}, 20'000'000, {{"seed", 7}}, root, true);
    Ensure(klvk::Filesystem::ReadTextFile(path) == marker, "automatic recording overwrote an existing file");
    size_t saved = 0;
    for (const auto& entry : std::filesystem::directory_iterator(root))
    {
        if (entry.path() == path) continue;
        Ensure(
            entry.path().filename().string().starts_with("record_") && entry.path().extension() == ".json" &&
                klvk::LoadRunConfig(entry.path(), root).application.at("seed") == 7,
            "invalid recording after a name collision");
        ++saved;
    }
    Ensure(saved == 1, "expected one recording after a name collision");

    for (bool fixed : {false, true})
    {
        recorder.Write({320, 240}, fixed ? std::optional<u64>{20'000'000} : std::nullopt, {{"seed", 7}}, root);
        const std::array<std::string_view, 5> arguments{
            "--klvk",
            "replay",
            "session.json",
            "--presentation",
            "offscreen"};
        const auto config = klvk::ParseRunArguments(arguments, root).config.value();
        Ensure(config.exit.frame == 2, "final input lost its follow-up frame");
        Ensure(
            config.show_diagnostic_window && config.initial_imgui_settings == "[Window][Controls]\nPos=10,20\n",
            "replay lost the recorded UI state");
        Ensure(config.application.at("seed") == 7, "replay lost application data");
        Ensure(config.clock.fixed_step_ns.has_value() == fixed, "replay changed the recorded clock mode");
        QuitObserver quit(events);
        std::vector<klvk::InputEvent> applied;
        klvk::DiagnosticReplayScheduler replay(
            config,
            events,
            [&](const klvk::InputEvent& event) { applied.push_back(event); });
        replay.AdvanceInput(1, klvk::TimerDuration::zero());
        Ensure(
            applied.size() == 1 && std::get<klvk::KeyInput>(applied.front()).key == klvk::Key::W,
            "replay missed the last key press");
        Ensure(replay.TakeDialogAnswer() == answer && !replay.TakeDialogAnswer(), "recorded dialog responses changed");
        replay.Advance(1, klvk::TimerDuration::zero());
        Ensure(quit.GetCount() == 0, "replay stopped before rendering the final input effect");
        replay.Advance(2, klvk::TimerDuration{20'000'000});
        Ensure(quit.GetCount() == 1, "replay did not stop after the final input effect");
        replay.EnsureComplete();
    }
}

void TestRecordedFrameClock()
{
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path =
        std::filesystem::temp_directory_path() / ("klvk_recorded_clock_" + std::to_string(nonce) + ".json");
    auto cleanup = edt::OnScopeLeave([&] { std::filesystem::remove(path); });
    klvk::events::EventManager events;
    klvk::DiagnosticInputRecorder recorder(path, events, edt::Vec2f{160.f, 120.f});
    std::vector<u64> durations(120, 8'333'333);
    durations.push_back(20'000'001);
    durations.push_back(42'000'000);
    durations.push_back(5'000'000);
    klvk::ApplicationFrameClock live_clock;
    klvk::ApplicationFrameClock::TimePoint frame_start{std::chrono::seconds{1}};
    live_clock.Initialize(std::nullopt, {}, frame_start);
    std::vector<float> live_deltas;
    float recorded_distance = 0.f;
    for (size_t frame = 0; frame != durations.size(); ++frame)
    {
        recorder.BeginFrame(frame + 1);
        frame_start += std::chrono::nanoseconds{durations[frame]};
        live_clock.RegisterFrameStart(frame_start);
        live_deltas.push_back(live_clock.GetLastFrameDurationSeconds());
        recorder.RecordFrameDuration(live_clock.GetLastFrameDurationNanoseconds(), live_deltas.back());
        if (frame == 19) events.Emit(klvk::events::OnKey{.key = klvk::Key::W, .action = klvk::InputAction::Press});
        recorded_distance += live_deltas.back();
    }
    recorder.BeginFrame(durations.size() + 1);
    recorder.Write({320, 240}, std::nullopt, nlohmann::json::object(), path.parent_path());
    const auto config = klvk::LoadRunConfig(path, path.parent_path());
    Ensure(config.exit.frame == durations.size(), "measured recording counted a pending frame");
    Ensure(
        config.initial_cursor_position == edt::Vec2f{160.f, 120.f},
        "recorded frame clock lost the initial cursor position");
    Ensure(!config.show_diagnostic_window, "recording added a diagnostic window");
    Ensure(!config.clock.fixed_step_ns.has_value(), "recording substituted a fixed simulation clock");
    Ensure(config.input.size() == 1 && config.input.front().frame == 20, "recording changed input frame association");
    Ensure(config.clock.frame_durations_ns == durations, "recording did not preserve measured frame durations");
    klvk::ApplicationFrameClock clock;
    clock.Initialize(config.clock.fixed_step_ns, config.clock.frame_durations_ns);
    u64 elapsed = 0;
    float replayed_distance = 0.f;
    for (size_t frame = 0; frame != durations.size(); ++frame)
    {
        clock.RegisterFrameStart();
        elapsed += durations[frame];
        Ensure(
            std::bit_cast<u32>(clock.GetLastFrameDurationSeconds()) == std::bit_cast<u32>(live_deltas[frame]),
            "replay changed the live simulation delta bits");
        Ensure(
            std::bit_cast<u32>(config.clock.imgui_frame_durations_seconds[frame]) ==
                std::bit_cast<u32>(live_deltas[frame]),
            "recording changed the ImGui delta bits");
        replayed_distance += clock.GetLastFrameDurationSeconds();
        Ensure(clock.GetLastFrameDurationNanoseconds() == durations[frame], "replay changed a frame duration");
        Ensure(clock.GetElapsedTime(frame).count() == elapsed, "recorded logical time did not accumulate durations");
        Ensure(
            std::abs(clock.GetCurrentFrameStartTime(frame) - clock.GetRelativeTimeSeconds(frame)) < 0.000'001f,
            "recorded frame timestamp used wall time");
    }
    Ensure(
        std::bit_cast<u32>(replayed_distance) == std::bit_cast<u32>(recorded_distance),
        "replayed delta-time movement diverged from recording");
    clock.RegisterFrameStart();
    Ensure(
        clock.GetLastFrameDurationNanoseconds() == durations.back(),
        "extended replay did not retain its final duration");
    clock.Initialize(20'000'000);
    clock.RegisterFrameStart();
    Ensure(clock.GetLastFrameDurationNanoseconds() == 20'000'000, "fixed clock did not survive recorded-clock reset");
    Ensure(clock.GetElapsedTime(3).count() == 60'000'000, "fixed clock logical time changed");
    recorder.Write({320, 240}, 20'000'000, nlohmann::json::object(), path.parent_path());
    const auto fixed_config = klvk::LoadRunConfig(path, path.parent_path());
    Ensure(fixed_config.exit.frame == durations.size(), "fixed recording counted a pending frame");
    Ensure(
        fixed_config.clock.fixed_step_ns == 20'000'000 && fixed_config.clock.frame_durations_ns.empty() &&
            fixed_config.clock.imgui_frame_durations_seconds.empty(),
        "fixed recording retained variable frame durations");
    auto application_only_document = klvk::RunConfigToJson(config);
    application_only_document["clock"].erase("imgui_frame_durations_seconds");
    klvk::Filesystem::WriteFile(path, klvk::AsBytes(application_only_document.dump()));
    const auto application_only_config = klvk::LoadRunConfig(path, path.parent_path());
    Ensure(
        application_only_config.clock.frame_durations_ns == durations &&
            application_only_config.clock.imgui_frame_durations_seconds.empty(),
        "recorded clock without separate ImGui durations was rejected");
    for (const auto& invalid : std::vector<nlohmann::json>{
             {{"mode", "recorded"}, {"frame_durations_ns", nlohmann::json::array()}},
             {{"mode", "recorded"}, {"frame_durations_ns", {0}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {-1}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {1.5}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {std::numeric_limits<u64>::max(), 1}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10}}, {"step_ns", 10}},
             {{"mode", "fixed"}, {"frame_durations_ns", {10}}, {"step_ns", 10}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10}}, {"imgui_frame_durations_seconds", {0}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10}}, {"imgui_frame_durations_seconds", {-1}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10}}, {"imgui_frame_durations_seconds", {1e100}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10}}, {"imgui_frame_durations_seconds", {1e-100}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10}}, {"imgui_frame_durations_seconds", {nullptr}}},
             {{"mode", "recorded"}, {"frame_durations_ns", {10, 20}}, {"imgui_frame_durations_seconds", {0.01}}},
             {{"mode", "recorded"},
              {"frame_durations_ns", {10}},
              {"imgui_frame_durations_seconds", nlohmann::json::array()}},
             {{"mode", "fixed"}, {"step_ns", 10}, {"imgui_frame_durations_seconds", {0.01}}}})
    {
        auto document = klvk::RunConfigToJson(config);
        document["clock"] = invalid;
        klvk::Filesystem::WriteFile(path, klvk::AsBytes(document.dump()));
        EnsureThrows(
            [&] { (void)klvk::LoadRunConfig(path, path.parent_path()); },
            "invalid recorded clock was accepted");
    }
}

void TestReplayPacingAndLiveContinuation()
{
    using namespace std::chrono_literals;
    using TimePoint = klvk::ApplicationFrameClock::TimePoint;
    const std::array<u64, 2> durations{200'000'000, 400'000'000};
    klvk::ApplicationFrameClock clock;
    clock.Initialize(std::nullopt, durations, TimePoint{1s});
    clock.RegisterFrameStart(TimePoint{1s});
    Ensure(!clock.GetFramePacingDeadline(true, TimePoint{1s}), "uncapped replay requested sleep");
    Ensure(!clock.HasFinishedRecordedFrames(), "replay finished before its final frame");
    clock.SetTargetFramerate(100.f);
    Ensure(
        clock.GetFramePacingDeadline(true, TimePoint{1s + 1ms}) == TimePoint{1s + 10ms},
        "replay FPS limit followed recorded time instead of wall time");
    clock.RegisterFrameStart(TimePoint{1s + 10ms});
    Ensure(clock.GetElapsedTime(2).count() == 600'000'000, "FPS limit changed logical elapsed time");
    Ensure(clock.HasFinishedRecordedFrames(), "replay did not finish on its final frame");
    clock.ResumeLiveTime(2);
    clock.RegisterFrameStart(TimePoint{1s + 25ms});
    Ensure(clock.GetLastFrameDurationNanoseconds() == 15'000'000, "live continuation repeated a recorded delta");
    Ensure(
        std::abs(clock.GetCurrentFrameStartTime(3) - 0.615f) < 0.000'001f,
        "live continuation reset or jumped the logical clock");
    Ensure(!clock.HasFinishedRecordedFrames(), "live clock still reported recorded frames");
    Ensure(!clock.GetFramePacingDeadline(false, TimePoint{1s + 25ms}), "disabled pacing requested sleep");
    Ensure(
        clock.GetFramePacingDeadline(true, TimePoint{1s + 26ms}) == TimePoint{1s + 35ms},
        "live continuation lost the configured FPS limit");

    clock.Initialize(500'000'000, {}, TimePoint{2s});
    clock.RegisterFrameStart(TimePoint{2s});
    Ensure(
        clock.GetFramePacingDeadline(true, TimePoint{2s + 1ms}) == TimePoint{2s + 10ms},
        "fixed replay ignored the FPS limit");
    Ensure(clock.GetElapsedTime(2).count() == 1'000'000'000, "FPS limit changed the fixed logical clock");
    clock.SetTargetFramerate(std::nullopt);
    Ensure(!clock.GetFramePacingDeadline(true, TimePoint{2s + 1ms}), "uncapped fixed replay requested sleep");
    clock.ResumeLiveTime(2);
    clock.RegisterFrameStart(TimePoint{2s + 15ms});
    Ensure(clock.GetLastFrameDurationNanoseconds() == 15'000'000, "cancelled fixed replay retained its fixed step");
    Ensure(
        std::abs(clock.GetCurrentFrameStartTime(3) - 1.015f) < 0.000'001f,
        "cancelling fixed replay reset logical time");

    const auto now = klvk::ApplicationFrameClock::Clock::now();
    clock.Initialize(std::nullopt, durations, now);
    clock.RegisterFrameStart(now);
    clock.RegisterFrameStart(now);
    const auto recorded_elapsed = clock.GetElapsedTime(2);
    clock.ResumeLiveTime(2);
    Ensure(clock.GetElapsedTime(2) >= recorded_elapsed, "live elapsed time moved backwards after replay");
    Ensure(clock.GetRelativeTimeSeconds(2) >= 0.6f, "relative live time lost the recorded time offset");
}

void TestRecordedImGuiTimingAndLayout()
{
    glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
    Ensure(glfwInit() == GLFW_TRUE, "failed to initialize headless GLFW");
    auto terminate_glfw = edt::OnScopeLeave([] { glfwTerminate(); });
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    GLFWwindow* window = glfwCreateWindow(320, 240, "ImGui timing test", nullptr, nullptr);
    Ensure(window != nullptr, "failed to create a headless GLFW window");
    auto destroy_window = edt::OnScopeLeave([&] { glfwDestroyWindow(window); });
    const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
    const auto path = std::filesystem::temp_directory_path() / ("klvk_imgui_clock_" + std::to_string(nonce) + ".json");
    auto cleanup = edt::OnScopeLeave([&] { std::filesystem::remove(path); });
    klvk::events::EventManager events;
    klvk::DiagnosticInputRecorder recorder(path, events, edt::Vec2f{160.f, 120.f});
    std::array<float, 3> live_durations{};
    for (bool replay : {false, true})
    {
        ImGui::CreateContext();
        auto destroy_imgui = edt::OnScopeLeave([] { ImGui::DestroyContext(); });
        ImGuiIO& io = ImGui::GetIO();
        io.IniFilename = nullptr;
        io.Fonts->AddFontDefault();
        Ensure(io.Fonts->Build(), "failed to build the ImGui timing font atlas");
        Ensure(ImGui_ImplGlfw_InitForVulkan(window, false), "failed to initialize headless ImGui input");
        auto shutdown_backend = edt::OnScopeLeave([] { ImGui_ImplGlfw_Shutdown(); });
        const auto config = replay ? klvk::LoadRunConfig(path, path.parent_path()) : klvk::RunConfig{};
        if (replay)
        {
            Ensure(config.show_diagnostic_window, "recording lost the diagnostic window");
            klvk::ApplicationImGui::LoadSettings(config.initial_imgui_settings);
        }
        else
            ImGui::LoadIniSettingsFromMemory("[Window][Controls]\nPos=80,80\nSize=120,100\n\n");
        constexpr std::array times{1.0, 1.016666667, 1.6};
        for (size_t frame = 0; frame != times.size(); ++frame)
        {
            glfwSetTime(times[frame]);
            ImGui_ImplGlfw_NewFrame();
            io.AddFocusEvent(true);
            io.AddMousePosEvent(100.f, 100.f);
            io.AddMouseButtonEvent(ImGuiMouseButton_Left, frame != 1);
            const float duration = klvk::ApplicationImGui::BeginFrame(
                replay ? std::optional<u64>{16'666'667} : std::nullopt,
                replay ? std::optional<float>{config.clock.imgui_frame_durations_seconds[frame]} : std::nullopt);
            if (replay)
            {
                Ensure(
                    std::bit_cast<u32>(duration) == std::bit_cast<u32>(live_durations[frame]),
                    "replay changed the ImGui interaction delta");
            }
            else
            {
                if (frame == 0) recorder.RecordInitialUi(klvk::ApplicationImGui::SaveSettings(), true);
                live_durations[frame] = duration;
                recorder.BeginFrame(frame + 1);
                recorder.RecordFrameDuration(16'666'667, duration);
            }
            ImGui::SetNextWindowPos({200.f, 10.f}, ImGuiCond_FirstUseEver);
            ImGui::Begin("Controls", nullptr, ImGuiWindowFlags_NoTitleBar);
            ImGui::Button("Action", {60.f, 40.f});
            if (frame == 2)
            {
                Ensure(ImGui::IsItemClicked(), "click missed the button in the saved window layout");
                Ensure(ImGui::IsMouseClicked(ImGuiMouseButton_Left), "timing test lost the second click");
                Ensure(
                    !ImGui::IsMouseDoubleClicked(ImGuiMouseButton_Left),
                    "replay turned separate clicks into a double click");
            }
            ImGui::End();
            ImGui::EndFrame();
        }
        if (!replay) recorder.Write({320, 240}, std::nullopt, nlohmann::json::object(), path.parent_path());
        const float fixed_duration = klvk::ApplicationImGui::BeginFrame(20'000'000);
        Ensure(
            std::bit_cast<u32>(fixed_duration) ==
                std::bit_cast<u32>(klvk::TimerDurationToSeconds(klvk::TimerDuration{20'000'000})),
            "fixed-clock ImGui timing changed");
        ImGui::EndFrame();
    }
}

void Run()
{
    TestRecordedFrameClock();
    TestRecordingCompletion();
    TestReplayPacingAndLiveContinuation();
    TestRecordedImGuiTimingAndLayout();
    TestFramePhasesAndCompletion();
    TestTimeCatchUpAndAfterLastCapture();
    TestCheckpointCapturePlan();
    TestCaptureBatchStateTransitions();
    TestDisabledVideoRecording();
    TestVideoRecording();
    TestDiagnosticOutputWrites();
    klvk::tests::RunDiagnosticFramebufferReadbackTests();
    klvk::tests::RunDiagnosticInputPlayerTests();
}

}  // namespace

int main()
{
    try
    {
        Run();
        fmt::println("diagnostic replay tests passed");
        return 0;
    }
    catch (const std::exception& exception)
    {
        fmt::println(stderr, "{}", exception.what());
        return 1;
    }
}
