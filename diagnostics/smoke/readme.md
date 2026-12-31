# Diagnostic smoke tests

This suite renders offscreen snapshots of 19 klvk examples. Compare a development branch against a fresh
`main` baseline on the same machine, API, GPU and driver. Generate images locally because drivers and shader
compilers can produce different results.

The suite excludes `curve_fractal`. Its workers generate random palettes and submit work asynchronously,
so the same fixed frame can contain different curves. Check new cases by capturing twice and comparing
the images on each backend before relying on them as regression baselines.

## Choose the consumer

Run the commands below from the workspace’s `deps/klvk` checkout. Capture searches for `yae_workspace.json`
above the working directory first, then above the runner. It requires `active_project` to name an entry in
`projects`. Pass `--project-dir /path/to/consumer` to override that choice or to run outside a workspace.
The consumer must include klvk. Capture uses `yae run` to build each target, stage its content and use
the configured GPU launcher.

## Choose the graphics API

Pass `--api vulkan` or `--api opengl` to `capture` to require that API in every example. If the requested API
or a required feature is unavailable, the capture fails. Omit the option to keep each project's settings.
Use `--api auto` to explicitly request automatic selection.

```sh
python3 diagnostics/smoke/smoke_test.py capture --api vulkan --output /tmp/klvk-smoke/vulkan
python3 diagnostics/smoke/smoke_test.py capture --api opengl --output /tmp/klvk-smoke/opengl
python3 diagnostics/smoke/smoke_test.py compare \
  --baseline /tmp/klvk-smoke/vulkan --candidate /tmp/klvk-smoke/opengl \
  --cross-api --diff-output /tmp/klvk-smoke/api-diff
```

By default comparison requires exact equality. `--cross-api` requires explicit captures from both APIs.
Every image must have mean absolute channel error at most 0.5 on the 0–255 scale. At most 1% of its pixels
may differ by more than 32 in any channel. Adjust these bounds with `--max-mean-delta` and
`--max-outlier-fraction`. Inspect the difference images for small local defects that these limits can miss.
For a prebuilt suite, pass `--bin-dir build/bin` to capture from the consumer directory with `--project-dir .`.

Use a separate
baseline for each API when testing a branch. Manifests record the requested API in `requested_api` and
the comparison report carries both requests. An omitted choice or `auto` leaves the actual API unspecified
in the report.

## Capture and compare a branch

Run the first capture while klvk is checked out on an up-to-date `main`:

```sh
python3 diagnostics/smoke/smoke_test.py capture --output /tmp/klvk-smoke/main
```

Switch klvk to the development branch and capture it:

```sh
python3 diagnostics/smoke/smoke_test.py capture --output /tmp/klvk-smoke/branch
```

Compare the two runs:

```sh
python3 diagnostics/smoke/smoke_test.py compare \
  --baseline /tmp/klvk-smoke/main \
  --candidate /tmp/klvk-smoke/branch \
  --diff-output /tmp/klvk-smoke/diff
```

Comparison is deliberately strict: any changed RGB pixel returns a failure. The console and `diff/report.json` record
changed-pixel counts, maximum channel delta, mean absolute channel delta, and image hashes. Each file under `diff/` is
an absolute per-channel RGB difference image for visual inspection. Capture manifests include a fingerprint of the
suite and diagnostic configs, so comparison refuses stale, partial, or mismatched runs.

If a branch changes `suite.json` or one of its configs, snapshot the branch's entire suite definition before switching
revisions. Use that same snapshot for both captures and the comparison; `--suite` is a global option and must precede
`capture` or `compare`:

```sh
# On the development branch:
rm -rf /tmp/klvk-smoke/suite
cp -a diagnostics/smoke /tmp/klvk-smoke/suite

# After switching klvk to an up-to-date main:
python3 diagnostics/smoke/smoke_test.py \
  --suite /tmp/klvk-smoke/suite/suite.json \
  capture --output /tmp/klvk-smoke/main

# After switching klvk back to the development branch:
python3 diagnostics/smoke/smoke_test.py \
  --suite /tmp/klvk-smoke/suite/suite.json \
  capture --output /tmp/klvk-smoke/branch
python3 diagnostics/smoke/smoke_test.py \
  --suite /tmp/klvk-smoke/suite/suite.json \
  compare \
  --baseline /tmp/klvk-smoke/main \
  --candidate /tmp/klvk-smoke/branch \
  --diff-output /tmp/klvk-smoke/diff
```

Copying the complete directory is important because config paths are relative to `suite.json`. A shared snapshot keeps
the manifest fingerprints identical without weakening stale- or mismatched-suite detection.

The runner invokes `yae run TARGET -- --klvk run FILE [--api API]` with an absolute path to each generated
[version 2 configuration](../../documentation/diagnostics.md#version-2-json). The suite and capture manifests
have independent format versions. All cases use offscreen presentation and a fixed 16,666,667 ns step.
Most capture 320×240 images without the UI. The text case captures the UI at 640×480. Kiki and Markdown
capture the composited UI at 1120×700. Falling sand exercises mouse movement, clicking, scrolling and
key events. Tetris uses a fixed sequence of movement and rotation keys.

To check the runner and manifest validation without building or rendering, run
`python3 -B diagnostics/smoke/test_smoke_test.py`.
