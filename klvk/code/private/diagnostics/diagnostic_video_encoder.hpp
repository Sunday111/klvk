#pragma once

#include <cstddef>
#include <memory>
#include <vector>

#include "klvk/run_config.hpp"

namespace klvk
{

class DiagnosticVideoEncoder
{
public:
    DiagnosticVideoEncoder(const VideoConfig& video, edt::Vec2<u32> size, u64 frame_duration_ns);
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
