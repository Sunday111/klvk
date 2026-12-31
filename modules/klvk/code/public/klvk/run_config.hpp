#pragma once

#include <filesystem>
#include <nlohmann/json.hpp>
#include <optional>
#include <span>
#include <string>
#include <string_view>
#include <utility>
#include <variant>
#include <vector>

#include "clip/command.hpp"
#include "edt/math/matrix.hpp"
#include "klvk/input.hpp"
#include "klvk/integral_aliases.hpp"
#include "klvk_rhi/policy.hpp"

namespace klvk
{

enum class Presentation : u8
{
    Visible,
    Hidden,
    Offscreen,
};

// Trigger points are exact nanoseconds. A configuration may spell them in
// seconds for a human author; the parser rounds once and everything downstream
// works in integers, so a replayed run reproduces its recording exactly.
struct ClockConfig
{
    std::optional<u64> fixed_step_ns;
    std::vector<u64> frame_durations_ns;
};

struct CaptureConfig
{
    std::optional<u64> frame;
    std::optional<u64> time_ns;
    std::filesystem::path path;
    bool include_ui = true;
    bool generated_path = false;
};

enum class VideoEncoding : u8
{
    Av1,
    H264,
    Mpeg4,
};

enum class VideoEncodingDevice : u8
{
    Cpu,
    Gpu,
};

struct VideoConfig
{
    static constexpr u8 kMaximumCompressionLevel = 10;

    std::filesystem::path path;
    VideoEncoding encoding = VideoEncoding::Av1;
    VideoEncodingDevice encoding_device = VideoEncodingDevice::Cpu;
    u8 compression_level = 3;
    bool include_ui = true;
    bool log_ffmpeg = true;
    bool generated_path = false;
};

// A checkpoint is a hash of the rendered framebuffer at one frame. Recorded on
// a blessed run and re-checked on later ones, checkpoints answer the question a
// replay actually needs answered: not "is this bit-exact" but "at which frame
// did it stop matching".
struct Checkpoint
{
    u64 frame = 0;
    u64 hash = 0;

    friend bool operator==(const Checkpoint&, const Checkpoint&) = default;
};

struct CheckpointConfig
{
    // Checkpoints are taken at every multiple of this frame count.
    u64 every_frames = 0;
    bool include_ui = false;
    // Empty until a run is blessed; a later run compares against these.
    std::vector<Checkpoint> expected;
};

struct MouseMoveInput
{
    edt::Vec2f position{};

    friend bool operator==(const MouseMoveInput&, const MouseMoveInput&) = default;
};

struct MouseButtonInput
{
    MouseButton button = MouseButton::Left;
    InputAction action = InputAction::Release;

    friend bool operator==(const MouseButtonInput&, const MouseButtonInput&) = default;
};

struct MouseScrollInput
{
    edt::Vec2f offset{};

    friend bool operator==(const MouseScrollInput&, const MouseScrollInput&) = default;
};

struct KeyInput
{
    Key key = Key::Tab;
    InputAction action = InputAction::Release;

    friend bool operator==(const KeyInput&, const KeyInput&) = default;
};

struct TextInput
{
    u32 codepoint = 0;

    friend bool operator==(const TextInput&, const TextInput&) = default;
};

struct FocusLostInput
{
    friend bool operator==(const FocusLostInput&, const FocusLostInput&) = default;
};

using InputEvent =
    std::variant<MouseMoveInput, MouseButtonInput, MouseScrollInput, KeyInput, TextInput, FocusLostInput>;

struct InputConfig
{
    std::optional<u64> frame;
    std::optional<u64> time_ns;
    InputEvent event;
};

// What the user answered when the application asked for a file. A replay serves
// these back in the order they were recorded instead of putting a dialog on
// screen, so a session that opened one still replays headlessly.
struct DialogConfig
{
    u64 frame = 0;
    // Nothing when the dialog was dismissed. A relative path resolves against the
    // executable directory, so a recording survives being replayed from another
    // build tree.
    std::optional<std::filesystem::path> answer;

    friend bool operator==(const DialogConfig&, const DialogConfig&) = default;
};

struct ExitConfig
{
    std::optional<u64> frame;
    std::optional<u64> time_ns;
    bool after_last_capture = false;
};

struct RunConfig
{
    static constexpr u32 kVersion = 2;

    Presentation presentation = Presentation::Visible;
    std::optional<edt::Vec2<u32>> framebuffer_size;
    std::optional<edt::Vec2f> initial_cursor_position;
    std::string initial_kiki_settings;
    bool show_diagnostic_window = false;
    ClockConfig clock;
    std::vector<InputConfig> input;
    std::vector<CaptureConfig> captures;
    std::vector<DialogConfig> dialogs;
    std::optional<VideoConfig> video;
    std::optional<CheckpointConfig> checkpoints;
    ExitConfig exit;
    nlohmann::json application = nlohmann::json::object();
    std::optional<rhi::RenderingSettings> rendering;

    [[nodiscard]] bool HasExitCondition() const noexcept
    {
        return exit.frame.has_value() || exit.time_ns.has_value() || exit.after_last_capture;
    }

    [[nodiscard]] bool ResumesLiveAfterReplay() const noexcept
    {
        return presentation == Presentation::Visible && !clock.frame_durations_ns.empty() && !HasExitCondition();
    }
};

// Every path in the result is absolute: those written relative in the document
// are resolved against the executable directory here, so nothing downstream has
// to know where the process was launched from.
[[nodiscard]] RunConfig LoadRunConfig(
    const std::filesystem::path& path,
    const std::filesystem::path& executable_directory);

// Inverse of the parser, kept beside it so the two cannot drift apart: the
// result is a document LoadRunConfig accepts verbatim. Times are
// written as exact 'time_ns'/'step_ns', never as seconds.
[[nodiscard]] nlohmann::json RunConfigToJson(const RunConfig& config);

struct RunArguments
{
    clip::Result application_arguments;
    std::optional<RunConfig> config;
    std::optional<std::filesystem::path> input_record_path;
    bool generated_input_record_path = false;
    std::optional<std::filesystem::path> write_checkpoints_path;
    std::string help;
    bool replay = false;
    bool graphics_probe = false;
    bool graphics_json = false;
    bool safe_graphics = false;
    std::optional<std::filesystem::path> rendering_path;
    // Explicit overrides apply after loading the project or recording settings.
    std::optional<rhi::Backend> api;
    std::vector<std::pair<rhi::Feature, rhi::Policy>> feature_overrides;
};

[[nodiscard]] RunArguments ParseRunArguments(
    std::span<const std::string_view> arguments,
    const std::filesystem::path& executable_directory,
    clip::Command application = clip::Command("app"),
    VideoEncodingDevice default_video_device = VideoEncodingDevice::Cpu);
[[nodiscard]] RunArguments ParseRunArguments(
    int argc,
    char** argv,
    void (*configure)(clip::Command&) = nullptr,
    VideoEncodingDevice default_video_device = VideoEncodingDevice::Cpu);

}  // namespace klvk
