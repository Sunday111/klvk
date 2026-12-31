#pragma once

#include <array>
#include <filesystem>

#include "json/json_reader.hpp"
#include "klvk/run_config.hpp"

namespace klvk
{

class RunConfigJson
{
public:
    [[nodiscard]] static RunConfig Read(const JsonReader& root, bool recording);
    [[nodiscard]] static nlohmann::json Write(const RunConfig& config);
    static void ResolvePaths(RunConfig& config, const std::filesystem::path& executable_directory);
    static void ValidateCombination(const RunConfig& config);
    [[nodiscard]] static u64 StepFromFps(double fps);

    static constexpr auto kPresentationNames = std::to_array<JsonReader::EnumName<Presentation>>({
        {.name = "visible", .value = Presentation::Visible},
        {.name = "hidden", .value = Presentation::Hidden},
        {.name = "offscreen", .value = Presentation::Offscreen},
    });
    static constexpr std::string_view kPresentationExpectation = "'visible', 'hidden', or 'offscreen'";

    static constexpr auto kEncodingNames = std::to_array<JsonReader::EnumName<VideoEncoding>>({
        {.name = "av1", .value = VideoEncoding::Av1},
        {.name = "h264", .value = VideoEncoding::H264},
        {.name = "mpeg4", .value = VideoEncoding::Mpeg4},
    });
    static constexpr std::string_view kEncodingExpectation = "'av1', 'h264', or 'mpeg4'";

    static constexpr auto kEncodingDeviceNames = std::to_array<JsonReader::EnumName<VideoEncodingDevice>>({
        {.name = "cpu", .value = VideoEncodingDevice::Cpu},
        {.name = "gpu", .value = VideoEncodingDevice::Gpu},
    });
    static constexpr std::string_view kEncodingDeviceExpectation = "'cpu' or 'gpu'";

private:
    static constexpr auto kActionNames = std::to_array<JsonReader::EnumName<InputAction>>({
        {.name = "press", .value = InputAction::Press},
        {.name = "release", .value = InputAction::Release},
    });
    static constexpr std::string_view kActionExpectation = "'press' or 'release'";

    static constexpr auto kMouseButtonNames = std::to_array<JsonReader::EnumName<MouseButton>>({
        {.name = "left", .value = MouseButton::Left},
        {.name = "right", .value = MouseButton::Right},
        {.name = "middle", .value = MouseButton::Middle},
        {.name = "button4", .value = MouseButton::Button4},
        {.name = "button5", .value = MouseButton::Button5},
    });
    static constexpr std::string_view kMouseButtonExpectation = "'left', 'right', 'middle', 'button4', or 'button5'";

    // Exactly one of these is present on every scheduled entry, spelled as a
    // frame or as a time. Read in one place so captures, input and exit agree.
    struct Trigger
    {
        std::optional<u64> frame;
        std::optional<u64> time_ns;
    };

    [[nodiscard]] static std::optional<u64> ReadOptionalFrame(const JsonReader& object);
    [[nodiscard]] static std::optional<u64> ReadOptionalTime(const JsonReader& object);
    [[nodiscard]] static Trigger ReadTrigger(const JsonReader& object);

    [[nodiscard]] static edt::Vec2f ReadFloatVector(const JsonReader& value);
    [[nodiscard]] static std::optional<edt::Vec2<u32>> ReadFramebufferSize(const JsonReader& root);
    [[nodiscard]] static ClockConfig ReadClock(const JsonReader& root);
    [[nodiscard]] static InputConfig ReadInput(const JsonReader& value);
    [[nodiscard]] static CaptureConfig ReadCapture(const JsonReader& value);
    [[nodiscard]] static DialogConfig ReadDialog(const JsonReader& value);
    [[nodiscard]] static VideoConfig ReadVideo(const JsonReader& value);
    [[nodiscard]] static CheckpointConfig ReadCheckpoints(const JsonReader& value);
    static void ReadExit(const JsonReader& root, RunConfig& config);

    static void ValidateExitDomain(const RunConfig& config);

    static void
    WriteTrigger(nlohmann::json& object, const std::optional<u64>& frame, const std::optional<u64>& time_ns);
    [[nodiscard]] static nlohmann::json WriteInputEvent(const InputEvent& event);
};

}  // namespace klvk
