#include "diagnostic_window.hpp"

#include <fmt/format.h>

#include <algorithm>
#include <atomic>
#include <exception>
#include <filesystem>
#include <kiki/ui.hpp>
#include <ranges>
#include <stop_token>
#include <string>
#include <string_view>
#include <thread>
#include <utility>

#include "edt/threading/thread_name.hpp"
#include "klvk/diagnostics/perf_recorder.hpp"
#include "klvk/diagnostics/speedscope_exporter.hpp"

namespace klvk
{
namespace
{

[[nodiscard]] std::string_view CaptureStateName(PerfRecorder::CaptureState state)
{
    switch (state)
    {
    case PerfRecorder::CaptureState::Recording:
        return "Recording";
    case PerfRecorder::CaptureState::Paused:
        return "Paused";
    case PerfRecorder::CaptureState::Finalizing:
        return "Stopping";
    case PerfRecorder::CaptureState::Captured:
        return "Stopped";
    case PerfRecorder::CaptureState::Failed:
        return "Failed";
    }
    return "Unknown";
}

void DrawWrappedText(kiki::Context& ui, std::string_view text)
{
    const float width = ui.Available().x();
    while (!text.empty())
    {
        size_t end = 0;
        float used = 0.f;
        while (end < text.size() && text[end] != '\n')
        {
            size_t next = end + 1;
            while (next < text.size() && (static_cast<unsigned char>(text[next]) & 0xc0) == 0x80) ++next;
            used += ui.Measure(text.substr(end, next - end)).x();
            if (end != 0 && used > width) break;
            end = next;
        }
        ui.Text(text.substr(0, end));
        text.remove_prefix(end);
        if (text.starts_with('\n')) text.remove_prefix(1);
    }
}

[[nodiscard]] std::filesystem::path SpeedscopePath(const PerfRecorder::Capture& capture)
{
    std::filesystem::path result = capture.data_path;
    result.replace_extension(".linux-perf.txt");
    return result;
}

}  // namespace

struct DiagnosticWindow::ExportJob
{
    std::filesystem::path perf_data_path;
    std::filesystem::path output_path;
    std::filesystem::path log_path;
    SpeedscopeExporter::Result result;
    std::atomic<bool> finished = false;
    std::jthread worker;
};

DiagnosticWindow::DiagnosticWindow(PerfRecorder& perf_recorder, SpeedscopeExporter& speedscope_exporter) noexcept
    : perf_recorder_(perf_recorder),
      speedscope_exporter_(speedscope_exporter)
{
}

DiagnosticWindow::~DiagnosticWindow()
{
    perf_recorder_.Finish();
    for (const std::unique_ptr<ExportJob>& job : export_jobs_) job->worker.request_stop();
    export_jobs_.clear();
}

void DiagnosticWindow::StartExport(
    const std::filesystem::path& perf_data_path,
    const std::filesystem::path& output_path,
    const std::filesystem::path& log_path)
{
    auto job = std::make_unique<ExportJob>();
    job->perf_data_path = perf_data_path;
    job->output_path = output_path;
    job->log_path = log_path;
    ExportJob* const job_ptr = job.get();
    export_jobs_.push_back(std::move(job));
    job_ptr->worker = std::jthread(
        [this, job_ptr](const std::stop_token& stop_token)
        {
            edt::SetCurrentThreadName("klvk_speedscope");
            try
            {
                job_ptr->result = speedscope_exporter_.Export(
                    job_ptr->perf_data_path,
                    job_ptr->output_path,
                    job_ptr->log_path,
                    stop_token);
            }
            catch (const std::exception& error)
            {
                job_ptr->result = {
                    .state = SpeedscopeExporter::ResultState::Failed,
                    .error = error.what(),
                };
            }
            job_ptr->finished.store(true, std::memory_order_release);
        });
}

DiagnosticWindow::ExportJob* DiagnosticWindow::FindExport(const std::filesystem::path& perf_data_path) noexcept
{
    for (const std::unique_ptr<ExportJob>& export_job : export_jobs_ | std::views::reverse)
    {
        if (export_job->perf_data_path == perf_data_path) return export_job.get();
    }
    return nullptr;
}

void DiagnosticWindow::Draw(kiki::Context& ui, bool replaying)
{
    perf_recorder_.Update();

    const edt::Vec2f position{20.f, std::clamp(ui.Size().y() - 60.f, 0.f, 460.f)};
    const bool expanded = ui.BeginWindow("klvk Diagnostics", {.position = position, .collapsed = true});
    if (expanded && ui.Header("CPU profiler", true))
    {
        ui.BeginDisabled(replaying);
        if (!perf_recorder_.IsAvailable())
        {
            DrawWrappedText(ui, perf_recorder_.GetLastError());
        }
        else
        {
            if (perf_recorder_.IsRecording())
            {
                ui.Text("Recording");
                if (ui.Button("Pause")) perf_recorder_.Pause();
                ui.SameLine();
                if (ui.Button("Stop")) perf_recorder_.Stop();
            }
            else if (perf_recorder_.IsPaused())
            {
                ui.Text("Paused");
                if (ui.Button("Resume")) perf_recorder_.Resume();
                ui.SameLine();
                if (ui.Button("Stop")) perf_recorder_.Stop();
            }
            else if (perf_recorder_.IsFinalizing())
            {
                ui.Text("Stopping record...");
                ui.BeginDisabled();
                ui.Button("New record");
                ui.EndDisabled();
            }
            else if (ui.Button("New record"))
            {
                (void)perf_recorder_.Start();
            }

            ui.Text("Output directory:");
            const std::string output = perf_recorder_.GetOutputDirectory().string();
            DrawWrappedText(ui, output);
            if (ui.Button("Copy output path")) ui.SetClipboard(output);

            bool export_running = false;
            for (const std::unique_ptr<ExportJob>& job : export_jobs_)
            {
                if (!job->finished.load(std::memory_order_acquire)) export_running = true;
            }

            const std::span captures = perf_recorder_.GetCaptures();
            if (!captures.empty())
            {
                ui.Separator();
                for (const PerfRecorder::Capture& capture : captures)
                {
                    ui.PushId(capture.number);
                    const std::string summary =
                        fmt::format("Record {}: {}", capture.number, CaptureStateName(capture.state));
                    ui.Text(summary);
                    if (capture.state == PerfRecorder::CaptureState::Captured)
                    {
                        ExportJob* const export_job = FindExport(capture.data_path);
                        if (export_job == nullptr)
                        {
                            ui.BeginDisabled(export_running || !speedscope_exporter_.IsAvailable());
                            if (ui.Button("Export to Speedscope"))
                            {
                                StartExport(capture.data_path, SpeedscopePath(capture), capture.log_path);
                            }
                            ui.EndDisabled();
                            if (!speedscope_exporter_.IsAvailable())
                            {
                                DrawWrappedText(ui, speedscope_exporter_.GetUnavailableReason());
                            }
                        }
                        else if (!export_job->finished.load(std::memory_order_acquire))
                        {
                            ui.Progress(-1.f, "Exporting...");
                            if (ui.Button("Cancel export")) export_job->worker.request_stop();
                        }
                        else if (export_job->result.state == SpeedscopeExporter::ResultState::Complete)
                        {
                            ui.Text("Export complete");
                            if (ui.Button("Copy Speedscope path"))
                            {
                                const std::string path = export_job->output_path.string();
                                ui.SetClipboard(path);
                            }
                        }
                        else if (export_job->result.state == SpeedscopeExporter::ResultState::Empty)
                        {
                            ui.Text("No samples to export");
                        }
                        else
                        {
                            if (export_job->result.state == SpeedscopeExporter::ResultState::Cancelled)
                            {
                                ui.Text("Export cancelled");
                            }
                            else
                            {
                                DrawWrappedText(ui, export_job->result.error);
                            }
                            ui.BeginDisabled(export_running);
                            if (ui.Button("Retry export"))
                            {
                                StartExport(capture.data_path, SpeedscopePath(capture), capture.log_path);
                            }
                            ui.EndDisabled();
                        }
                    }
                    if (!capture.error.empty()) DrawWrappedText(ui, capture.error);
                    ui.PopId();
                }
            }

            if (!perf_recorder_.GetLastError().empty())
            {
                ui.Separator();
                DrawWrappedText(ui, perf_recorder_.GetLastError());
            }
        }
        ui.EndDisabled();
    }
    ui.EndWindow();
}

}  // namespace klvk
