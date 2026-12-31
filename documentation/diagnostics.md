# Running, recording and diagnostics

All bundled examples accept the same klvk commands. From a YAE consumer project, put application arguments
after YAE's `--` separator and before `--klvk`. Everything after `--klvk` belongs to klvk. Omit the namespace
for ordinary interactive use. Use `--help` for combined help or `--klvk --help` for engine commands.

```sh
yae run klvk_minimal_cube_example -- --help
yae run klvk_minimal_cube_example -- --klvk help
yae run klvk_minimal_cube_example -- --klvk help run
yae run klvk_minimal_cube_example -- --klvk graphics --api opengl --json
yae run klvk_minimal_cube_example -- --klvk run \
  --presentation offscreen --size 800x600 --fps 60 --frames 30 --capture cube.png --capture-frame 30
yae run klvk_minimal_cube_example -- --klvk run \
  --size 1920x1080 --fps 60 --frames 600 --video cube.mp4 --codec h264 --video-ui off
yae run klvk_painter2d_example -- --klvk run /tmp/painter-run.json
```

## Commands

| Command | Purpose |
| --- | --- |
| `graphics [--json]` | Report the selected offscreen device and its features without starting the application loop. |
| `run [FILE]` | Render from options, optionally starting with a JSON configuration. |
| `record [FILE]` | Write an interactive session to FILE or generate a filename. Use `--config FILE` for initial settings. |
| `replay FILE` | Watch a session or export its recorded frames. |
| `help [COMMAND]` | Show available commands or help for one command. Each command also accepts `--help`. |

Use `--option VALUE` or `--option=VALUE`. The configuration supplies the starting values. Explicit options
override them before validation and graphics initialization. Relative klvk paths, including the configuration
itself and outputs named inside it, resolve against the executable directory (usually `<build>/bin`).
Application arguments and opaque `application` data follow the application's own conventions.

| Options | Meaning |
| --- | --- |
| `--api auto\|vulkan\|opengl` | Automatic selection prefers hardware Vulkan, hardware OpenGL, software Vulkan, then software OpenGL. Explicit choices limit selection to that API. |
| `--features NAME=POLICY,...` | Override individual features. For example, `--features depth=required,wireframe=disabled`. Use `auto` to restore automatic selection. |
| `--safe-graphics` | Ignore saved rendering settings and apply explicit CLI options. Application requirements still apply. |
| `--presentation visible\|hidden\|offscreen`, `--size WIDTHxHEIGHT` | Select window visibility and framebuffer dimensions. |
| `--fps RATE` | Fix the simulation step at the reciprocal of the rate, rounded to nanoseconds. |
| `--frames COUNT`, `--seconds DURATION` | Choose one exit condition in frames or logical seconds. |
| `--video [FILE]`, `--codec av1\|h264\|mpeg4`, `--device cpu\|gpu` | Write an MP4 with the selected encoder. |
| `--compression 0..10`, `--video-ui on\|off` | Set compression and whether the video includes the UI. |
| `--capture [FILE]`, `--capture-frame FRAME` | Capture frame 1 by default. Omit FILE for a generated PNG name or specify a .png or .ppm file. |
| `--checkpoint-every COUNT`, `--write-checkpoints FILE` | Schedule periodic framebuffer hashes and optionally save the reference configuration. |

Graphics options apply to `graphics`, `run`, `record` and `replay`. Recordings store the selected API and
feature policies in an optional `rendering` object, for example
`{"version":1,"backend":"opengl","features":{"depth":"required"}}`. Replays default to those settings.
Use `--klvk replay session.json --api auto` to let another machine choose an API. Keep separate checkpoint
baselines for each API and driver because small rasterization differences can change hashes.

## Version 2 JSON

Configurations and recordings share the same format. Set `version` to `2`. Use JSON for multiple captures,
input events, dialog responses, reference hashes, or application settings. For example, save this as
`/tmp/painter-run.json` for the painter command above.

```json
{
  "version": 2,
  "presentation": "offscreen",
  "size": [800, 600],
  "clock": {"mode": "fixed", "step_ns": 16666667},
  "initial_cursor_position": [400, 300],
  "input": [
    {"frame": 1, "type": "mouse_move", "position": [400, 300]},
    {"frame": 1, "type": "mouse_button", "button": "left", "action": "press"},
    {"frame": 2, "type": "mouse_button", "button": "left", "action": "release"},
    {"time_ns": 250000000, "type": "key", "key": "w", "action": "press"},
    {"time_ns": 500000000, "type": "key", "key": "w", "action": "release"}
  ],
  "captures": [
    {"frame": 1, "path": "captures/first.png", "include_ui": false},
    {"time_ns": 500000000, "path": "captures/half-second.png"}
  ],
  "exit": {"after_last_capture": true},
  "application": {"seed": 7}
}
```

## Presentation and framebuffer

`presentation` accepts:

| Value | Behavior |
| --- | --- |
| `visible` | A normal GLFW window, surface, and swapchain. |
| `hidden` | The GLFW surface and swapchain path without a visible desktop window. A display server is still required. |
| `offscreen` | Ordinary color/depth images, no GLFW initialization, native window, surface, swapchain, or display server. |

Presentation defaults to `visible` for ordinary runs and `offscreen` for video. Offscreen mode requires an explicit `size`.
Offscreen mode provides a `Window` abstraction, so existing applications continue to use the same size, viewport, and
input APIs. Hidden X11 runs briefly realize an undecorated window outside the desktop before hiding it because some
drivers otherwise report a fallback surface extent.

`size` fixes the output dimensions and is required for captures and checkpoints. The diagnostic runner
enforces it even when application initialization requests another window size.

## Exact time and triggers

Triggers use exactly one of:

- `frame`: a one-based rendered frame;
- `time_ns`: an exact unsigned nanosecond deadline;
- `time_seconds`: a hand-authored seconds value rounded to nanoseconds once during parsing.

Omit `clock` for measured time. A fixed clock specifies exactly one of `step_ns` and `fps`, for example
`{"mode": "fixed", "fps": 60}`. At 60 FPS the step rounds to 16,666,667 ns. Logical time is the integer
product of frame and step. Serialization writes the exact nanosecond step.

Time-triggered work occurs on the first rendered frame whose logical time reaches the deadline. Capture, checkpoint,
input, and exit scheduling use a diagnostic `TimerManager` separate from the application's manager, so application
catch-up work cannot delay diagnostic triggers. A fixed clock also controls Kiki time, and replay uses the
initial layout stored in the configuration.

## Input replay

`initial_cursor_position: [x, y]` seeds the framebuffer-pixel cursor position before replayed input.
It is required for mouse movement, button, or scroll events. Recordings include it so stationary clicks and the
first movement start at the recorded position without emitting a synthetic movement event.

`input` accepts these event shapes:

| Type | Required fields |
| --- | --- |
| `mouse_move` | `position: [x, y]` |
| `mouse_button` | `button`, `action` |
| `mouse_scroll` | `offset: [x, y]` |
| `key` | `key`, `action` |
| `text` | `codepoint` (integer Unicode scalar value) |
| `focus_lost` | No additional fields. Clears UI focus and cancels active interactions. |

Text events carry characters separately from physical keys, preserving keyboard layout and Unicode typing.
For example, `{"frame": 2, "type": "text", "codepoint": 233}` enters `é` into a focused text widget.

Every event also needs one trigger. Actions are `press` and `release`; mouse buttons are `left`, `right`, `middle`,
`button4`, and `button5`. Mouse positions use the same framebuffer-pixel coordinates as `Window::GetSize`.

Key names are lowercase. They include `a` through `z`, `0` through `9`, `f1` through `f12`, arrows, `page_up`,
`page_down`, `home`, `end`, `insert`, `delete`, `backspace`, `enter`, `escape`, `space`, `tab`, punctuation names,
`keypad_` names, and side-specific modifiers such as `left_ctrl` and `right_shift`.

Replay input is dispatched before the target frame's application tick. Real mouse and keyboard events are dropped
during playback. Visible replay reserves physical Escape for cancellation. A recorded Escape key event
still reaches the application and its widgets.

During playback, Kiki uses a private clipboard that starts empty. Copy and paste work within the
replay. The desktop clipboard is never read or changed by these actions. Live clipboard access
resumes with native input. Recordings omit desktop clipboard contents, so use `text` events when
a scripted run needs to enter text from outside the application.

## Record a session

Record with measured timing for ordinary playback. Choose a fixed step at recording time to enable MP4 export.

```sh
yae run klvk_falling_sand_example -- --klvk record
yae run klvk_falling_sand_example -- --klvk record session.json
yae run klvk_falling_sand_example -- --klvk replay session.json
yae run klvk_falling_sand_example -- --klvk record fixed.json --fps 60
yae run klvk_falling_sand_example -- --klvk replay fixed.json --video
```

Omit the filename to save a random `record_<hex>.json` beside the executable. klvk retries if the name
is taken and prints the final path when the window closes.
Generated JSON and MP4 filenames require a filesystem that supports hard links.

Recording uses a visible window, native input and dialogs. Close the window to finish. An optional
`--config FILE` can supply initial size, clock and application data. Leave out scripted input, dialog answers,
captures, video, checkpoints and exit conditions.

The file stores offscreen presentation, the framebuffer size, measured or fixed timing, frame-triggered input,
and a frame-based exit. File-dialog answers obtained through `Application::OpenFileDialog` and
`SaveFileDialog` are recorded too. Add `captures` or `checkpoints` to derive output from the replay.

The recording stores the starting [Kiki](kiki.md) layout in `initial_kiki_settings` and the diagnostic
panel visibility in `show_diagnostic_window`. Replay restores the layout before the first frame. Without
saved settings, scripted runs use the application's default layout. Recordings containing
`initial_imgui_settings` or `clock.imgui_frame_durations_seconds` are rejected. Record those sessions
again because pointer events depend on the original widget positions.

Events are pinned to the frame on which they arrived rather than wall-clock time. Consecutive cursor movements in
one frame collapse to their final position. The exit frame counts rendered frames and allows at least one
frame after the final input so its effect remains visible.

Ordinary recordings preserve each measured frame duration in `clock: {"mode": "recorded", "frame_durations_ns": [...]}`.
Both the application and Kiki use these durations. They advance logical time without introducing wall-clock delays.
Visible replay uses the application's configured target FPS, or runs
unrestricted when no target is set. Hidden and offscreen replay run as fast as possible.

If an explicit exit extends beyond the recorded frames, replay uses the final
duration until that condition is reached. To continue interactively after a measured recording, use
`--klvk run FILE` with `presentation` set to `visible` and `exit` omitted. After the final recorded frame, normal live
timing, native input, dialogs, and window resizing resume. Logical elapsed time continues from the recording's end, and held replay keys and mouse buttons
are released. Input and dialog entries must fall within the recorded frames.

Visible replay displays a shaded `REPLAY - Esc to stop` overlay. Pressing physical Escape cancels replay and
returns to live operation immediately, cancelling its scheduled exit, remaining captures, and checkpoint checks.
Pending GPU readbacks are discarded after the device is idle; already written output remains. Cancelling does not
write a partial checkpoint reference. The Escape press and release are consumed by replay controls; recorded Escape
events still reach the application. The overlay appears in visible captures and checkpoints that include UI, so
those hashes differ from offscreen replay. Captures excluding UI are unaffected.

Recording an explicitly fixed-clock run preserves that fixed step. Captures and checkpoints accept either clock;
video requires a fixed clock.
Mid-frame wall-clock observations and external clocks are not recorded.

File-dialog answers are stored under `dialogs` in request order:

```json
{
  "dialogs": [
    {"frame": 12, "answer": "content/scenes/example.json"},
    {"frame": 40}
  ]
}
```

An omitted `answer` means the user dismissed the dialog. Relative answers resolve against the executable directory.
Applications must use the `Application` dialog methods for these entries to be recorded and replayed.

Replay reproduces input, not every source of nondeterminism. Seed random generators, avoid wall-clock reads, and
control thread scheduling where those influence visible results. Application-specific replay settings belong in the
opaque `application` object and are available during `Initialize` through `GetRunApplicationConfig()`.

### Watch a replay

The `replay` command opens a visible window by default. Use `--presentation offscreen` for headless playback.
Exporting video selects offscreen rendering automatically. Replay needs the recorded size, a fixed or recorded
clock and a frame exit. It rejects `--size`, `--fps`, `--frames` and `--seconds` so event timing and geometry
stay intact.

```sh
yae run klvk_falling_sand_example -- --klvk replay session.json --presentation offscreen --capture first.png
```

Visible replay respects `Application::SetTargetFramerate`, including for fixed clocks. An unset target imposes
no FPS limit. Hidden and offscreen runs render as fast as possible.

## Framebuffer captures

Use `--capture` on `run` or `replay` to save a screenshot. JSON configurations can schedule multiple screenshots
with `captures`. Each entry requires a trigger. Both `path` and `include_ui` are optional. UI is included by default.

| CLI | JSON path | Output |
| --- | --- | --- |
| `--capture` | omitted | A unique `screenshot_<hex>.png` beside the executable |
| `--capture scene` | `"scene"` | `scene.png` |
| `--capture scene.png` | `"scene.png"` | Lossless RGB PNG |
| `--capture scene.ppm` | `"scene.ppm"` | Uncompressed binary RGB PPM (P6) |

Both formats use the same 8-bit RGB values and discard framebuffer alpha. Explicit paths are relative to the
executable unless absolute. klvk creates parent directories and replaces named files atomically. Automatic
names require hard-link support and retry on collision. The final path is printed after the write succeeds.

```json
{
  "captures": [
    {"frame": 1, "path": "captures/scene.ppm", "include_ui": false},
    {"time_ns": 1000000000, "path": "/tmp/scene-with-ui.png"}
  ],
  "exit": {"after_last_capture": true}
}
```

## Video

Checkpoint references omit automatically named video outputs. Use `--video` again to export a fresh copy.

With `--video` alone, klvk chooses a random `replay_<hex>.mp4` beside the recording for `replay`
or in the executable directory for `run`. If that name is taken, klvk tries another and prints the final path
when encoding finishes. An explicit `--video FILE.mp4` uses the supplied path, relative to the executable
directory unless absolute.

`video` records every rendered frame into an MP4 file:

```json
{
  "version": 2,
  "presentation": "offscreen",
  "size": [1920, 1080],
  "clock": {"mode": "fixed", "step_ns": 16666667},
  "video": {
    "path": "captures/run.mp4",
    "codec": "h264",
    "device": "cpu",
    "compression": 3,
    "include_ui": true,
    "log_ffmpeg": false
  },
  "exit": {"frame": 600}
}
```

Video requires offscreen presentation, a fixed clock, and even framebuffer dimensions. The clock supplies its frame
rate and exact timebase. `codec` is `av1` (default), `h264`, or `mpeg4`; `device` is `cpu` (default) or
`gpu`. Applications can pass `VideoEncodingDevice::Gpu` to `RunWithArguments` or `ParseRunArguments`
to default to GPU encoding for AV1 and H.264. An explicit `--device` takes precedence over `video.device`,
which takes precedence over the application default. MPEG-4 supports CPU only. GPU AV1 and H.264 select FFmpeg's NVIDIA encoders and fail clearly if the hardware or
encoder is unavailable.

`compression` ranges from 0 through 10 and defaults to 3. Higher values mean stronger compression and lower
quality. Level 0 is lossless for AV1 and H.264; MPEG-4 uses its highest-quality quantizer because it has no lossless
mode. CPU AV1 selects `libaom-av1` and falls back to `librav1e`; CPU H.264 uses `libx264`.

Pixel conversion and encoding run on a background thread behind a bounded three-frame queue. Rendering waits when the
queue is full, and shutdown drains and joins it. FFmpeg informational logging is enabled by default; set `log_ffmpeg`
to false to silence the `ffmpeg` logger.

## Checkpoints

Checkpoints hash the rendered framebuffer every `every_frames` frames. They locate the first frame at which a replay's
visible output diverges without storing an image for every frame.

```json
{
  "version": 2,
  "presentation": "offscreen",
  "size": [800, 600],
  "clock": {"mode": "fixed", "step_ns": 16666667},
  "checkpoints": {"every_frames": 10, "include_ui": false},
  "exit": {"frame": 120}
}
```

Checkpoints require an explicit framebuffer size and frame-based exit. UI is excluded by default. Bless a file with
the expected hashes, then run it normally. The output contains a `checkpoints.hashes` array of
`{"frame": 10, "hash": 1234}` entries. For example, save the configuration above as `/tmp/run.json` and run

```sh
yae run klvk_geometry_shader_example -- \
  --klvk run /tmp/run.json --write-checkpoints blessed.json
yae run klvk_geometry_shader_example -- --klvk run blessed.json
```

A mismatch produces a non-zero exit and reports the first divergent frame, expected hash, and actual hash. A hash
covers visible pixels rather than application state; divergence is detected only after it reaches the framebuffer.
Static scenes can also repeat the same hash at every checkpoint, so inspect the blessed hash sequence before treating
it as useful coverage.

## Exit behavior

Hidden and offscreen runs require `exit`. Visible runs can end manually. A visible fixed clock keeps its step
until you close the window or cancel replay. A visible recorded clock without an exit resumes live operation
after the last recorded frame.

A frame exit requires frame triggers for all input and captures. A time exit requires time triggers. Each
trigger must fall at or before the exit. Use `after_last_capture` to finish when all captures have been submitted.

When present, `exit` contains exactly one of `frame`, `time_ns`, `time_seconds`, or `after_last_capture`.
Before `RunWithArguments` returns, klvk finishes framebuffer writes and video encoding.

Applications that display progress can query a frame-based endpoint with `GetRunExitFrame`. It is empty for
ordinary runs and for diagnostic runs without a frame exit.

## Profiling

Ordinary interactive applications contain a collapsed `klvk Diagnostics` window. It can start Linux `perf` on
the current process, pause and resume recording, stop it, and export the result to the Linux perf text format accepted
by [Speedscope](https://www.speedscope.app). Recordings store the panel's visibility in `show_diagnostic_window`.
Replay restores the panel with profiling controls disabled. Recording defaults to showing the panel,
while `run` defaults to hiding it.

Profiles are stored under `perf-recordings/klvk-profile-<process-id>` next to `content`, with a numeric suffix when the
directory already exists. `perf` must be installed and permitted to profile the process.

The same components are public APIs:

- `PerfRecorder` creates raw `perf.data`; call `Start`, `Pause`, `Resume`, `Update`, `Stop`, and `Finish`.
- `SpeedscopeExporter` converts one raw recording, supports cancellation, and reports thread-safe byte progress.

Each exporter handles one operation at a time. Destruction safely finishes an active recorder.

## Regression suite

The [diagnostic smoke-test suite](../diagnostics/smoke/readme.md) captures a versioned set of examples and compares
candidate images against a baseline with exact changed-pixel metrics, hashes, and PPM difference images. Use it for
rendering-sensitive library changes rather than inventing one-off capture commands.
