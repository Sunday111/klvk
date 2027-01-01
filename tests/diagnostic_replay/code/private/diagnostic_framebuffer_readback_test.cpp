#include "diagnostics/capture/diagnostic_framebuffer_readback.hpp"

#include <chrono>
#include <cstddef>
#include <filesystem>
#include <fstream>
#include <initializer_list>
#include <iterator>
#include <string>
#include <vector>

#include "diagnostic_test_support.hpp"
#include "diagnostics/capture/diagnostic_video_recorder.hpp"
#include "edt/functional/on_scope_leave.hpp"
#include "klvk/filesystem/filesystem.hpp"
#include "klvk/image/image_decoder.hpp"

namespace klvk
{

class DiagnosticFramebufferReadbackTest
{
public:
    static void Run()
    {
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        const std::filesystem::path root =
            std::filesystem::temp_directory_path() / ("klvk_diagnostic_readback_test_" + std::to_string(nonce));
        std::filesystem::create_directories(root);
        auto cleanup = edt::OnScopeLeave([&] { std::filesystem::remove_all(root); });

        TestCaptureChannels(root);
        TestCheckpoints();
    }

private:
    static std::string Read(const std::filesystem::path& path)
    {
        std::ifstream stream(path, std::ios::binary);
        tests::Ensure(stream.is_open(), "failed to open written diagnostic PPM");
        return {std::istreambuf_iterator<char>(stream), std::istreambuf_iterator<char>()};
    }

    static std::string Ppm(std::initializer_list<unsigned char> rgb)
    {
        std::string result = "P6\n2 1\n255\n";
        for (unsigned char channel : rgb) result.push_back(static_cast<char>(channel));
        return result;
    }

    static void TestCaptureChannels(const std::filesystem::path& root)
    {
        const std::vector pixels{
            std::byte{1},
            std::byte{2},
            std::byte{3},
            std::byte{4},
            std::byte{250},
            std::byte{128},
            std::byte{0},
            std::byte{255},
        };
        const edt::Vec2<u32> extent{2, 1};

        const std::filesystem::path rgba = root / "nested" / "rgba.ppm";
        DiagnosticFramebufferReadback readback(0, std::nullopt);
        DiagnosticVideoRecorder video(RunConfig{});
        const std::vector outputs{CaptureConfig{.frame = 1, .time_ns = std::nullopt, .path = rgba}};
        tests::EnsureThrows(
            [&] { readback.ProcessPixels({2, 2}, pixels, false, outputs, 1, std::nullopt, video); },
            "readback accepted truncated RGBA data");
        tests::Ensure(
            readback.GetCheckpoints().empty() && !std::filesystem::exists(rgba),
            "invalid readback produced output");
        readback.ProcessPixels({2, 1}, pixels, false, outputs, 1, std::nullopt, video);
        tests::Ensure(
            readback.GetCheckpoints() ==
                std::vector{Checkpoint{.frame = 1, .hash = DiagnosticFramebufferReadback::HashPixels(pixels)}},
            "synchronous readback lost its checkpoint");
        tests::Ensure(Read(rgba) == Ppm({1, 2, 3, 250, 128, 0}), "RGBA PPM channels were reordered");

        const std::filesystem::path bgra = root / "bgra.ppm";
        DiagnosticFramebufferReadback::WriteCapture(
            {.frame = 1, .time_ns = std::nullopt, .path = bgra},
            extent,
            pixels,
            true);
        tests::Ensure(Read(bgra) == Ppm({3, 2, 1, 0, 128, 250}), "BGRA PPM channels were not converted");
        CaptureConfig capture{.frame = 1, .time_ns = std::nullopt, .path = root / "shot.png"};
        for (bool blue_first : {false, true})
        {
            DiagnosticFramebufferReadback::WriteCapture(capture, extent, pixels, blue_first);
            std::vector<u8> bytes;
            Filesystem::ReadFile(capture.path, bytes);
            const auto image = DecodeImage(bytes);
            const auto expected =
                blue_first ? std::vector<u8>{3, 2, 1, 0, 128, 250} : std::vector<u8>{1, 2, 3, 250, 128, 0};
            tests::Ensure(
                image && bytes.front() == 137 && image->format == PixelFormat::RGB8 && image->pixels == expected,
                "wrong PNG channels");
        }

        capture.generated_path = true;
        const auto original = Filesystem::ReadTextFile(capture.path);
        DiagnosticFramebufferReadback::WriteCapture(capture, extent, pixels, false);
        tests::Ensure(Filesystem::ReadTextFile(capture.path) == original, "automatic capture overwrote a file");
        size_t saved = 0;
        for (const auto& entry : std::filesystem::directory_iterator(root))
        {
            if (!entry.path().filename().string().starts_with("screenshot_")) continue;
            std::vector<u8> bytes;
            Filesystem::ReadFile(entry.path(), bytes);
            const auto image = DecodeImage(bytes);
            tests::Ensure(
                entry.path().extension() == ".png" && image && image->pixels == std::vector<u8>{1, 2, 3, 250, 128, 0},
                "invalid automatic screenshot");
            ++saved;
        }
        tests::Ensure(saved == 1, "expected one screenshot after a filename collision");
    }

    static void TestCheckpoints()
    {
        const std::vector first_pixels{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{4}};
        const std::vector changed_pixels{std::byte{1}, std::byte{2}, std::byte{3}, std::byte{5}};
        const u64 expected_hash = DiagnosticFramebufferReadback::HashPixels(first_pixels);
        tests::Ensure(expected_hash == 13'725'386'680'924'731'485ULL, "checkpoint hash algorithm changed unexpectedly");

        const CheckpointConfig config{
            .every_frames = 2,
            .include_ui = false,
            .expected = {{.frame = 2, .hash = expected_hash}, {.frame = 4, .hash = expected_hash}}};
        DiagnosticFramebufferReadback readback(2, config);
        readback.RecordCheckpoint(2, first_pixels);
        readback.RecordCheckpoint(4, changed_pixels);
        readback.RecordCheckpoint(6, changed_pixels);

        tests::Ensure(
            readback.GetCheckpoints() ==
                std::vector<Checkpoint>{
                    {.frame = 2, .hash = expected_hash},
                    {.frame = 4, .hash = DiagnosticFramebufferReadback::HashPixels(changed_pixels)},
                    {.frame = 6, .hash = DiagnosticFramebufferReadback::HashPixels(changed_pixels)}},
            "recorded checkpoints were incomplete or reordered");
        tests::Ensure(
            readback.GetFirstDivergence() == readback.GetCheckpoints()[1],
            "the earliest checkpoint divergence was not retained");
        tests::EnsureThrows([&] { readback.EnsureComplete(); }, "a divergent framebuffer was accepted");

        DiagnosticFramebufferReadback matching(1, config);
        matching.RecordCheckpoint(2, first_pixels);
        matching.EnsureComplete();
    }
};

namespace tests
{

void RunDiagnosticFramebufferReadbackTests()
{
    DiagnosticFramebufferReadbackTest::Run();
}

}  // namespace tests
}  // namespace klvk
