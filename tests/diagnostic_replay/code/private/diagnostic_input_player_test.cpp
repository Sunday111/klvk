#include "diagnostics/replay/diagnostic_input_player.hpp"

#define GLFW_INCLUDE_NONE
#include <GLFW/glfw3.h>

#include <array>
#include <chrono>
#include <cmath>
#include <filesystem>
#include <kiki/ui.hpp>
#include <memory>
#include <optional>
#include <string>
#include <string_view>

#include "diagnostic_test_support.hpp"
#include "diagnostics/diagnostic_runner.hpp"
#include "diagnostics/replay/input_recorder.hpp"
#include "edt/functional/on_scope_leave.hpp"
#include "klvk/application.hpp"
#include "klvk/camera/camera_3d.hpp"
#include "klvk/events/event_listener.hpp"
#include "klvk/events/event_manager.hpp"
#include "klvk/events/keyboard_events.hpp"
#include "klvk/events/mouse_events.hpp"
#include "klvk/window.hpp"
#include "platform/glfw/glfw_state.hpp"

namespace klvk
{

class DiagnosticInputPlayerTest
{
public:
    static void Run()
    {
        Application application;
        std::unique_ptr<Window> window = Window::CreateOffscreen(application, 320, 240);
        auto& ui = application.GetUi();
        auto control_down = [&]
        {
            return ui.KeyDown(kiki::Key::LeftCtrl) || ui.KeyDown(kiki::Key::RightCtrl);
        };

        std::optional<events::OnMouseMove> mouse_move;
        std::optional<events::OnMouseButton> mouse_button;
        std::optional<events::OnMouseScroll> mouse_scroll;
        std::optional<events::OnKey> key;
        auto listener =
            events::EventListener<events::OnMouseMove, events::OnMouseButton, events::OnMouseScroll, events::OnKey>::
                PtrFromFunctions(
                    [&](const events::OnMouseMove& event) { mouse_move = event; },
                    [&](const events::OnMouseButton& event) { mouse_button = event; },
                    [&](const events::OnMouseScroll& event) { mouse_scroll = event; },
                    [&](const events::OnKey& event) { key = event; });
        auto subscription = application.GetEventManager().AddEventListener(*listener);
        DiagnosticInputPlayer player(*window, Vec2f{2.5f, 4.25f});
        tests::Ensure(!window->HasInputFocus(), "an unfocused window accepted native input");
        window->SetPlatformInputEnabled(false);
        tests::Ensure(!window->IsFocused(), "replay changed native window focus");
        Camera3d camera;
        camera.SetRotation({.yaw = 0.f, .pitch = 0.f, .roll = 0.f});
        auto camera_listener = events::EventListener<events::OnMouseMove>::PtrFromFunctions(
            [&](const events::OnMouseMove& event)
            {
                if (!window->HasInputFocus() || !window->IsInInputMode() || ui.WantsMouse()) return;
                const Vec2f delta = (event.current - event.previous) * 0.01f;
                const auto rotation = camera.GetRotation();
                camera.SetRotation(
                    {.yaw = rotation.yaw + delta.x(), .pitch = rotation.pitch + delta.y(), .roll = rotation.roll});
            });
        auto camera_subscription = application.GetEventManager().AddEventListener(*camera_listener);

        player.Apply(MouseMoveInput{.position = {12.5f, 34.25f}});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(window->GetCursorPos() == Vec2f{12.5f, 34.25f}, "replayed cursor position was not stored");
        tests::Ensure(
            mouse_move.has_value() && mouse_move->previous == Vec2f{2.5f, 4.25f} &&
                mouse_move->current == Vec2f{12.5f, 34.25f},
            "replayed mouse movement did not emit the expected event");
        tests::Ensure(ui.MousePosition() == Vec2f{12.5f, 34.25f}, "replayed cursor did not reach Kiki");
        (void)ui.EndFrame();

        player.Apply(MouseButtonInput{.button = MouseButton::Right, .action = InputAction::Press});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(window->IsMouseButtonPressed(MouseButton::Right), "replayed mouse press was not stored");
        tests::Ensure(window->IsInInputMode(), "replayed right mouse press did not enter input mode");
        tests::Ensure(
            mouse_button.has_value() && mouse_button->button == MouseButton::Right &&
                mouse_button->action == InputAction::Press,
            "replayed mouse press did not emit the expected event");
        tests::Ensure(ui.MouseDown(kiki::ButtonId::Right), "replayed mouse press did not reach Kiki");
        (void)ui.EndFrame();
        player.Apply(MouseMoveInput{.position = {22.5f, 54.25f}});
        tests::Ensure(
            Near(camera.GetRotation().yaw, 0.1f) && Near(camera.GetRotation().pitch, 0.2f),
            "offscreen replay did not rotate the camera");
        player.Apply(MouseButtonInput{.button = MouseButton::Right, .action = InputAction::Release});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(!window->IsMouseButtonPressed(MouseButton::Right), "replayed mouse release was not stored");
        tests::Ensure(!window->IsInInputMode(), "replayed right mouse release did not leave input mode");
        tests::Ensure(!ui.MouseDown(kiki::ButtonId::Right), "replayed mouse release did not reach Kiki");
        (void)ui.EndFrame();

        player.Apply(MouseScrollInput{.offset = {-1.5f, 2.f}});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(
            mouse_scroll.has_value() && mouse_scroll->value == Vec2f{-1.5f, 2.f},
            "replayed mouse scroll did not emit the expected event");
        tests::Ensure(ui.Scroll() == Vec2f{-1.5f, 2.f}, "replayed mouse scroll did not reach Kiki");
        (void)ui.EndFrame();

        player.Apply(KeyInput{.key = Key::W, .action = InputAction::Press});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(window->IsKeyPressed(Key::W), "replayed key press was not stored");
        tests::Ensure(
            key.has_value() && key->key == Key::W && key->action == InputAction::Press,
            "replayed key press did not emit the expected event");
        tests::Ensure(ui.KeyDown(kiki::Key::W), "replayed key press did not reach Kiki");
        (void)ui.EndFrame();
        player.Apply(KeyInput{.key = Key::W, .action = InputAction::Release});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(!window->IsKeyPressed(Key::W), "replayed key release was not stored");
        tests::Ensure(!ui.KeyDown(kiki::Key::W), "replayed key release did not reach Kiki");
        (void)ui.EndFrame();

        player.Apply(KeyInput{.key = Key::LeftCtrl, .action = InputAction::Press});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(window->IsKeyPressed(Key::LeftCtrl), "replayed left modifier press was not stored");
        tests::Ensure(control_down(), "replayed left modifier press did not reach Kiki");
        (void)ui.EndFrame();
        player.Apply(KeyInput{.key = Key::RightCtrl, .action = InputAction::Press});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(window->IsKeyPressed(Key::RightCtrl), "replayed right modifier press was not stored");
        tests::Ensure(control_down(), "replayed right modifier press did not reach Kiki");
        (void)ui.EndFrame();
        player.Apply(KeyInput{.key = Key::LeftCtrl, .action = InputAction::Release});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(
            !window->IsKeyPressed(Key::LeftCtrl) && window->IsKeyPressed(Key::RightCtrl),
            "releasing one replayed modifier cleared both sides");
        tests::Ensure(control_down(), "releasing one replayed modifier cleared Kiki's aggregate modifier");
        (void)ui.EndFrame();
        player.Apply(KeyInput{.key = Key::RightCtrl, .action = InputAction::Release});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(!window->IsKeyPressed(Key::RightCtrl), "replayed right modifier release was not stored");
        tests::Ensure(!control_down(), "replayed final modifier release did not reach Kiki");
        window->SetPlatformInputEnabled(true);
        tests::Ensure(!window->HasInputFocus(), "ending replay did not restore native focus gating");
        (void)ui.EndFrame();
        window->SetPlatformInputEnabled(false);
        window->SetFixedFramebufferSize({320, 240});
        player.Apply(KeyInput{.key = Key::W, .action = InputAction::Press});
        player.Apply(KeyInput{.key = Key::LeftCtrl, .action = InputAction::Press});
        player.Apply(MouseButtonInput{.button = MouseButton::Right, .action = InputAction::Press});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        (void)ui.EndFrame();
        const auto rotation_before_finish = camera.GetRotation();
        mouse_move.reset();
        player.Finish();
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(window->IsPlatformInputEnabled(), "live input was not restored");
        tests::Ensure(!window->HasInputFocus(), "live input retained synthetic focus");
        tests::Ensure(window->keys_.none() && window->mouse_buttons_.none(), "live input retained held replay input");
        tests::Ensure(!window->IsInInputMode(), "live input retained captured cursor mode");
        tests::Ensure(
            !ui.KeyDown(kiki::Key::W) && !control_down() && !ui.MouseDown(kiki::ButtonId::Right),
            "Kiki retained held replay input");
        tests::Ensure(
            !mouse_move && Near(camera.GetRotation().yaw, rotation_before_finish.yaw),
            "finishing replay emitted a cursor jump");
        tests::Ensure(!window->fixed_framebuffer_size_, "live continuation kept the framebuffer size locked");
        (void)ui.EndFrame();
        TestVisibleReplayControls(application);
        TestRecordedCursor(false);
        TestRecordedCursor(true);

        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto recording_path =
            std::filesystem::temp_directory_path() / ("klvk_text_input_test_" + std::to_string(nonce) + ".json");
        auto remove_recording = edt::OnScopeLeave([&] { std::filesystem::remove(recording_path); });
        constexpr auto kCodepoints = std::to_array<u32>({'7', 0xE9, 0x4E2D});
        {
            DiagnosticInputRecorder recorder(recording_path, application.GetEventManager(), window->GetCursorPos());
            recorder.BeginFrame(3);
            for (u32 codepoint : kCodepoints) window->OnTextInput(codepoint);
            tests::Ensure(recorder.GetRecordedEventCount() == kCodepoints.size(), "typing was not recorded");
            recorder.Write({320, 240}, 16'666'667, nlohmann::json::object(), recording_path.parent_path());
        }
        const auto recording = LoadRunConfig(recording_path, recording_path.parent_path());
        tests::Ensure(
            recording.initial_cursor_position == window->GetCursorPos(),
            "text recording lost the initial cursor position");
        tests::Ensure(recording.input.size() == kCodepoints.size(), "recorded typing did not survive JSON");
        for (size_t index = 0; index != kCodepoints.size(); ++index)
        {
            tests::Ensure(recording.input[index].frame == 3, "recorded typing lost its frame");
            tests::Ensure(
                std::get<TextInput>(recording.input[index].event).codepoint == kCodepoints[index],
                "recorded typing changed its Unicode codepoint");
        }

        std::string text;
        auto draw_text_input = [&]
        {
            ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
            ui.BeginWindow("Text input test", {.size = {250.f, 120.f}});
            const auto location = ui.Cursor() + Vec2f{10.f, 10.f};
            ui.InputText("Text", text).Apply(text);
            ui.EndWindow();
            (void)ui.EndFrame();
            return location;
        };
        const Vec2f location = draw_text_input();
        player.Apply(MouseMoveInput{.position = location});
        player.Apply(MouseButtonInput{.button = MouseButton::Left, .action = InputAction::Press});
        draw_text_input();
        player.Apply(MouseButtonInput{.button = MouseButton::Left, .action = InputAction::Release});
        draw_text_input();
        tests::Ensure(ui.WantsText(), "replayed click did not focus the text input");
        for (const InputConfig& input : recording.input) player.Apply(input.event);
        draw_text_input();
        tests::Ensure(text == "7é中", "replayed Unicode typing did not edit the widget");
        player.Apply(FocusLostInput{});
        tests::Ensure(!ui.WantsText(), "replayed focus loss retained keyboard capture");
    }

private:
    static void TestRecordedCursor(bool move_before_press)
    {
        Application application;
        auto& ui = application.GetUi();
        auto window = Window::CreateOffscreen(application, 320, 240);
        window->cursor_ = {160.f, 120.f};
        window->SetPlatformInputEnabled(false);
        Camera3d camera;
        camera.SetRotation({.yaw = 0.f, .pitch = 0.f, .roll = 0.f});
        size_t mouse_moves = 0;
        auto listener = events::EventListener<events::OnMouseMove>::PtrFromFunctions(
            [&](const events::OnMouseMove& event)
            {
                ++mouse_moves;
                if (!window->HasInputFocus() || !window->IsInInputMode()) return;
                const Vec2f delta = (event.current - event.previous) * 0.01f;
                const auto rotation = camera.GetRotation();
                camera.SetRotation(
                    {.yaw = rotation.yaw + delta.x(), .pitch = rotation.pitch + delta.y(), .roll = rotation.roll});
            });
        auto subscription = application.GetEventManager().AddEventListener(*listener);
        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto path =
            std::filesystem::temp_directory_path() / ("klvk_cursor_recording_" + std::to_string(nonce) + ".json");
        auto remove_recording = edt::OnScopeLeave([&] { std::filesystem::remove(path); });
        {
            DiagnosticInputRecorder recorder(path, application.GetEventManager(), window->GetCursorPos());
            recorder.BeginFrame(1);
            window->OnMouseMove({160.f, 120.f});
            if (move_before_press) window->OnMouseMove({165.f, 125.f});
            window->OnMouseButton(MouseButton::Right, InputAction::Press);
            window->OnMouseMove({170.f, 130.f});
            window->OnMouseMove({180.f, 140.f});
            window->OnMouseMove({180.f, 140.f});
            window->OnMouseButton(MouseButton::Right, InputAction::Release);
            tests::Ensure(
                recorder.GetRecordedEventCount() == (move_before_press ? 4u : 3u),
                "initial position changed motion collapsing or duplicate suppression");
            recorder.Write({320, 240}, 16'666'667, nlohmann::json::object(), path.parent_path());
        }
        const auto expected_rotation = camera.GetRotation();
        const auto recording = LoadRunConfig(path, path.parent_path());
        tests::Ensure(
            recording.initial_cursor_position == Vec2f{160.f, 120.f},
            "recording did not preserve the initial cursor position");
        window = Window::CreateOffscreen(application, 320, 240);
        window->SetPlatformInputEnabled(false);
        camera.SetRotation({.yaw = 0.f, .pitch = 0.f, .roll = 0.f});
        mouse_moves = 0;
        DiagnosticInputPlayer player(*window, recording.initial_cursor_position);
        tests::Ensure(mouse_moves == 0, "initial cursor position emitted a synthetic movement");
        tests::Ensure(window->GetCursorPos() == Vec2f{160.f, 120.f}, "replay did not seed the window cursor");
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(ui.MousePosition() == Vec2f{160.f, 120.f}, "replay did not seed the Kiki cursor");
        (void)ui.EndFrame();
        for (const InputConfig& input : recording.input) player.Apply(input.event);
        tests::Ensure(
            Near(camera.GetRotation().yaw, expected_rotation.yaw) &&
                Near(camera.GetRotation().pitch, expected_rotation.pitch),
            "recorded first movement or collapsed mouse-look changed camera rotation");
        const Vec2f initial_position = *recording.initial_cursor_position;
        window = Window::CreateOffscreen(application, 320, 240);
        window->SetPlatformInputEnabled(false);
        camera.SetRotation({.yaw = 0.f, .pitch = 0.f, .roll = 0.f});
        DiagnosticInputPlayer source(*window, initial_position);
        {
            DiagnosticInputRecorder recorder(path, application.GetEventManager(), initial_position);
            recorder.BeginFrame(1);
            source.Apply(MouseButtonInput{.button = MouseButton::Right, .action = InputAction::Press});
            recorder.BeginFrame(5);
            source.Apply(MouseMoveInput{.position = {180.f, 140.f}});
            source.Apply(MouseMoveInput{.position = {190.f, 150.f}});
            recorder.Write({320, 240}, 16'666'667, nlohmann::json::object(), path.parent_path());
        }
        const auto source_rotation = camera.GetRotation();
        const auto rerecorded = LoadRunConfig(path, path.parent_path());
        tests::Ensure(
            rerecorded.initial_cursor_position == initial_position,
            "re-recording a replay lost its known initial cursor position");
        window = Window::CreateOffscreen(application, 320, 240);
        window->SetPlatformInputEnabled(false);
        camera.SetRotation({.yaw = 0.f, .pitch = 0.f, .roll = 0.f});
        DiagnosticInputPlayer destination(*window, rerecorded.initial_cursor_position);
        for (const InputConfig& input : rerecorded.input)
        {
            destination.Apply(input.event);
        }
        tests::Ensure(
            rerecorded.input.size() == 2 && rerecorded.input[0].frame == 1 && rerecorded.input[1].frame == 5,
            "re-recording changed input frames or failed to collapse consecutive movements");
        tests::Ensure(
            Near(camera.GetRotation().yaw, source_rotation.yaw) &&
                Near(camera.GetRotation().pitch, source_rotation.pitch),
            "re-recording a replay changed its first mouse movement");
    }

    static void TestVisibleReplayControls(Application& application)
    {
        glfwInitHint(GLFW_PLATFORM, GLFW_PLATFORM_NULL);
        GlfwState glfw;
        glfw.Initialize();
        glfwDefaultWindowHints();
        glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
        Window window(application, 320, 240);
        auto& ui = application.GetUi();
        glfw.ConfigureUi(window);
        auto cleanup = edt::OnScopeLeave([&] { ui.SetClipboardHandlers({}, {}); });
        ui.SetClipboard("native");

        auto* handle = GlfwState::Handle(window);
        const auto key_callback = glfwSetKeyCallback(handle, nullptr);
        glfwSetKeyCallback(handle, key_callback);
        const auto focus_callback = glfwSetWindowFocusCallback(handle, nullptr);
        glfwSetWindowFocusCallback(handle, focus_callback);
        tests::Ensure(key_callback && focus_callback, "missing GLFW input callbacks");

        const auto nonce = std::chrono::steady_clock::now().time_since_epoch().count();
        const auto path = std::filesystem::temp_directory_path() / ("klvk_focus_" + std::to_string(nonce) + ".json");
        auto remove_recording = edt::OnScopeLeave([&] { std::filesystem::remove(path); });
        {
            DiagnosticInputRecorder recorder(path, application.GetEventManager(), window.GetCursorPos());
            key_callback(handle, GLFW_KEY_A, 0, GLFW_PRESS, 0);
            focus_callback(handle, GLFW_FALSE);
            key_callback(handle, GLFW_KEY_B, 0, GLFW_PRESS, 0);
            recorder.Write({320, 240}, 16'666'667, nlohmann::json::object(), path.parent_path());
        }
        const auto recording = LoadRunConfig(path, path.parent_path());
        tests::Ensure(
            recording.input.size() == 3 && std::holds_alternative<FocusLostInput>(recording.input[1].event),
            "focus loss was not recorded in order");
        key_callback(handle, GLFW_KEY_A, 0, GLFW_RELEASE, 0);
        key_callback(handle, GLFW_KEY_B, 0, GLFW_RELEASE, 0);
        window.SetPlatformInputEnabled(false);
        tests::Ensure(ui.Clipboard().empty(), "replay read the native clipboard");
        ui.SetClipboard("replay");
        tests::Ensure(ui.Clipboard() == "replay", "replay clipboard did not retain copied text");
        {
            DiagnosticInputPlayer focus_player(window);
            for (const auto& input : recording.input) focus_player.Apply(input.event);
            focus_callback(handle, GLFW_FALSE);
            ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
            tests::Ensure(
                !ui.KeyDown(Key::A) && ui.KeyDown(Key::B),
                "recorded focus changes or native focus filtering diverged during replay");
            (void)ui.EndFrame();
            focus_player.Apply(KeyInput{.key = Key::A, .action = InputAction::Release});
            focus_player.Apply(KeyInput{.key = Key::B, .action = InputAction::Release});
        }
        window.EnableReplayControls();

        RunConfig config;
        config.presentation = Presentation::Visible;
        config.clock.frame_durations_ns = {20'000'000};
        config.input.push_back(
            {.frame = 2, .time_ns = std::nullopt, .event = KeyInput{.key = Key::W, .action = InputAction::Press}});
        config.dialogs.push_back({.frame = 2, .answer = "unused.txt"});
        config.exit.frame = 3;
        auto runner = std::make_unique<DiagnosticRunner>(config, 2, application.GetEventManager(), window);
        DiagnosticInputPlayer player(window);
        player.Apply(KeyInput{.key = Key::Escape, .action = InputAction::Press});
        tests::Ensure(!window.ReplayStopRequested(), "recorded Escape cancelled replay");
        player.Apply(KeyInput{.key = Key::Escape, .action = InputAction::Release});
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        ui.Overlay("REPLAY - Esc to stop");
        tests::Ensure(!ui.EndFrame().empty(), "replay overlay produced no geometry");
        key_callback(handle, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
        tests::Ensure(window.ReplayStopRequested(), "native Escape did not request replay cancellation");
        runner->RestoreLiveInput();
        tests::Ensure(!runner->AnswersDialogs(), "cancelled replay still intercepted dialogs");
        runner.reset();
        tests::Ensure(window.IsPlatformInputEnabled(), "cancellation did not restore native input");
        tests::Ensure(ui.Clipboard() == "native", "replay changed the native clipboard");
        tests::Ensure(!window.IsKeyPressed(GLFW_KEY_ESCAPE), "cancellation leaked Escape to polling callers");
        key_callback(handle, GLFW_KEY_ESCAPE, 0, GLFW_REPEAT, 0);
        key_callback(handle, GLFW_KEY_ESCAPE, 0, GLFW_RELEASE, 0);
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(!ui.KeyDown(kiki::Key::Escape), "cancel Escape reached Kiki");
        (void)ui.EndFrame();
        key_callback(handle, GLFW_KEY_ESCAPE, 0, GLFW_PRESS, 0);
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        tests::Ensure(
            window.IsKeyPressed(Key::Escape) && ui.KeyDown(kiki::Key::Escape),
            "the next live Escape press was swallowed");
        tests::Ensure(!window.ReplayStopRequested(), "live Escape requested another cancellation");
        (void)ui.EndFrame();
        key_callback(handle, GLFW_KEY_ESCAPE, 0, GLFW_RELEASE, 0);
        ui.BeginFrame({320.f, 240.f}, 1.f / 60.f);
        (void)ui.EndFrame();
    }

    static bool Near(float first, float second) { return std::abs(first - second) < 0.000'001f; }
};

namespace tests
{

void RunDiagnosticInputPlayerTests()
{
    DiagnosticInputPlayerTest::Run();
}

}  // namespace tests
}  // namespace klvk
