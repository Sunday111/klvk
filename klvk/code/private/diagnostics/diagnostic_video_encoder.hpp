#pragma once

#include <cstddef>
#include <filesystem>
#include <memory>
#include <vector>

#include "klvk/integral_aliases.hpp"

namespace klvk
{

enum class VideoEncoding : u8;
enum class VideoEncodingDevice : u8;

class DiagnosticVideoEncoder
{
public:
    DiagnosticVideoEncoder(
        std::filesystem::path path,
        u32 width,
        u32 height,
        u64 frame_duration_ns,
        VideoEncoding encoding,
        VideoEncodingDevice encoding_device,
        u8 compression_level,
        bool log_ffmpeg);
    ~DiagnosticVideoEncoder();

    DiagnosticVideoEncoder(const DiagnosticVideoEncoder&) = delete;
    DiagnosticVideoEncoder& operator=(const DiagnosticVideoEncoder&) = delete;
    DiagnosticVideoEncoder(DiagnosticVideoEncoder&&) = delete;
    DiagnosticVideoEncoder& operator=(DiagnosticVideoEncoder&&) = delete;

    void WriteFrame(std::vector<std::byte> pixels, bool bgra, u64 frame_index);
    void Finish();

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};

}  // namespace klvk
