from __future__ import annotations

import io
import json
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

import smoke_test


def write_ppm(path: Path, width: int, height: int, pixels: bytes) -> None:
    path.write_bytes(f"P6\n{width} {height}\n255\n".encode("ascii") + pixels)


class SmokeTestTests(unittest.TestCase):
    def test_find_workspace_consumer(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            manifest = root / "yae_workspace.json"
            with patch.object(Path, "cwd", return_value=root / "deps" / "klvk"):
                manifest.write_text(json.dumps({"projects": ["games/demo"], "active_project": "games/demo"}), encoding="utf-8")
                self.assertEqual(smoke_test.default_project_directory(), root / "games/demo")
                manifest.write_text(json.dumps({
                    "projects": ["games/demo", "viewer"], "active_project": "viewer",
                }), encoding="utf-8")
                self.assertEqual(smoke_test.default_project_directory(), root / "viewer")
                for workspace in (
                    {"projects": ["a", "b"]},
                    {"projects": ["a"]},
                    {"projects": ["a"], "active_project": "missing"},
                    {"projects": ["../outside"]},
                    {"projects": [str(root / "absolute")]},
                ):
                    manifest.write_text(json.dumps(workspace), encoding="utf-8")
                    with self.assertRaises(smoke_test.SmokeTestError):
                        smoke_test.default_project_directory()

    def test_workspace_of_runner_is_a_fallback(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            runner = root / "deps" / "klvk" / "diagnostics" / "smoke"
            (root / "yae_workspace.json").write_text('{"projects":["game"],"active_project":"game"}', encoding="utf-8")
            with patch.object(Path, "cwd", return_value=root.parent), patch.object(smoke_test, "SUITE_DIRECTORY", runner):
                self.assertEqual(smoke_test.default_project_directory(), root / "game")

    def test_exact_images_match(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            pixels = bytes([0, 10, 20, 30, 40, 50])
            write_ppm(root / "baseline.ppm", 2, 1, pixels)
            write_ppm(root / "candidate.ppm", 2, 1, pixels)

            result = smoke_test.compare_images(
                root / "baseline.ppm",
                root / "candidate.ppm",
                root / "diff.ppm",
            )

            self.assertTrue(result.exact)
            self.assertEqual(result.changed_pixels, 0)
            self.assertEqual(smoke_test.read_ppm(root / "diff.ppm").pixels, bytes(6))

    def test_changed_pixels_and_channel_metrics_are_reported(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            write_ppm(root / "baseline.ppm", 2, 1, bytes([0, 10, 20, 30, 40, 50]))
            write_ppm(root / "candidate.ppm", 2, 1, bytes([10, 10, 15, 30, 40, 50]))

            result = smoke_test.compare_images(
                root / "baseline.ppm",
                root / "candidate.ppm",
                root / "diff.ppm",
            )

            self.assertFalse(result.exact)
            self.assertEqual(result.changed_pixels, 1)
            self.assertEqual(result.total_pixels, 2)
            self.assertEqual(result.maximum_channel_delta, 10)
            self.assertEqual(result.mean_absolute_channel_delta, 2.5)
            self.assertEqual(
                smoke_test.read_ppm(root / "diff.ppm").pixels,
                bytes([10, 0, 5, 0, 0, 0]),
            )

    def test_capture_paths_are_rewritten_without_changing_the_source(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            source = root / "source.json"
            destination = root / "generated" / "config.json"
            capture_directory = root / "captures"
            source.write_text(
                json.dumps(
                    {
                        "captures": [
                            {"frame": 1, "path": "early.ppm"},
                            {"frame": 2, "path": "nested/settled.ppm"},
                        ]
                    }
                ),
                encoding="utf-8",
            )

            filenames = smoke_test.prepare_config(source, destination, capture_directory)

            self.assertEqual(filenames, ["early.ppm", "settled.ppm"])
            generated = json.loads(destination.read_text(encoding="utf-8"))
            self.assertEqual(
                [capture["path"] for capture in generated["captures"]],
                [
                    str((capture_directory / "early.ppm").resolve()),
                    str((capture_directory / "settled.ppm").resolve()),
                ],
            )
            self.assertEqual(json.loads(source.read_text(encoding="utf-8"))["captures"][0]["path"], "early.ppm")

    def test_capture_uses_run_verb_and_validates_manifest(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            (root / "yae_project.json").write_text("{}", encoding="utf-8")
            source = smoke_test.SUITE_DIRECTORY / "configs" / "rendering.json"
            case = {"name": "example", "target": "target", "config": str(source)}
            suite = root / "suite.json"
            suite.write_text(json.dumps({"version": 1, "cases": [case]}), encoding="utf-8")
            output = root / "capture"
            args = smoke_test.make_parser().parse_args(
                ["--suite", str(suite), "capture", "--project-dir", str(root), "--output", str(output)]
            )

            def render(command: list[str], *, cwd: Path, check: bool) -> None:
                self.assertEqual(command[:-1], ["yae", "run", "--project_dir", str(root), "target", "--", "--klvk", "run"])
                self.assertEqual(cwd, root)
                self.assertTrue(check)
                config = Path(command[-1])
                self.assertTrue(config.is_absolute())
                run = smoke_test.load_json(config)
                self.assertEqual(run["version"], 2)
                self.assertEqual(run["presentation"], "offscreen")
                for capture in run["captures"]:
                    Path(capture["path"]).touch()

            with patch.object(smoke_test, "git_output", return_value=""), patch.object(
                smoke_test.subprocess, "run", side_effect=render
            ):
                smoke_test.capture(args)

            smoke_test.validate_capture_manifest(output, [case], suite)
            manifest = output / "manifest.json"
            original = smoke_test.load_json(manifest)
            self.assertIsNone(original["requested_api"])
            for change in ({"cases": []}, {"suite_fingerprint": "stale"}, {"requested_api": "invalid"}):
                manifest.write_text(json.dumps(original | change), encoding="utf-8")
                with self.assertRaises(smoke_test.SmokeTestError):
                    smoke_test.validate_capture_manifest(output, [case], suite)

    def test_capture_forwards_api_to_each_example_and_records_it_in_comparisons(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary).resolve()
            (root / "yae_project.json").write_text("{}", encoding="utf-8")
            source = smoke_test.SUITE_DIRECTORY / "configs" / "rendering.json"
            cases = [{"name": name, "target": name, "config": str(source)} for name in ("first", "second")]
            suite = root / "suite.json"
            suite.write_text(json.dumps({"version": 1, "cases": cases}), encoding="utf-8")
            parser = smoke_test.make_parser()
            for api in ("auto", "opengl", "vulkan"):
                output = root / api
                args = parser.parse_args([
                    "--suite", str(suite), "capture", "--project-dir", str(root),
                    "--output", str(output), "--api", api,
                ])

                def render(command: list[str], *, cwd: Path, check: bool) -> None:
                    self.assertEqual(command[5:8], ["--", "--klvk", "run"])
                    self.assertEqual(command[9:], ["--api", api])
                    for capture in smoke_test.load_json(Path(command[8]))["captures"]:
                        write_ppm(Path(capture["path"]), 1, 1, bytes(3))

                with patch.object(smoke_test, "git_output", return_value=""), patch.object(
                    smoke_test.subprocess, "run", side_effect=render
                ) as run:
                    smoke_test.capture(args)
                    self.assertEqual(run.call_count, len(cases))
                self.assertEqual(smoke_test.validate_capture_manifest(output, cases, suite), api)

            diff = root / "diff"
            smoke_test.compare(parser.parse_args([
                "--suite", str(suite), "compare", "--baseline", str(root / "vulkan"),
                "--candidate", str(root / "opengl"), "--diff-output", str(diff),
            ]))
            report = smoke_test.load_json(diff / "report.json")
            self.assertEqual(report["baseline_requested_api"], "vulkan")
            self.assertEqual(report["candidate_requested_api"], "opengl")
            self.assertEqual(report["changed_images"], 0)
            flags = ["--suite", str(suite), "compare", "--baseline", str(root / "vulkan"),
                     "--candidate", str(root / "opengl"), "--diff-output", str(diff)]
            frame = root / "opengl/first/early.ppm"
            write_ppm(frame, 1, 1, bytes([0, 1, 0]))
            with self.assertRaises(smoke_test.SmokeTestError):
                smoke_test.compare(parser.parse_args(flags))
            flags.append("--cross-api")
            smoke_test.compare(parser.parse_args(flags))
            write_ppm(frame, 1, 1, bytes([33, 0, 0]))
            with self.assertRaises(smoke_test.SmokeTestError):
                smoke_test.compare(parser.parse_args(flags + ["--max-mean-delta", "12"]))
            with self.assertRaises(smoke_test.SmokeTestError):
                smoke_test.compare(parser.parse_args(flags + ["--max-outlier-fraction", "1"]))
            flags[flags.index(str(root / "opengl"))] = str(root / "auto")
            with self.assertRaises(smoke_test.SmokeTestError):
                smoke_test.compare(parser.parse_args(flags))

    def test_capture_rejects_unknown_api(self) -> None:
        with patch("sys.stderr", new=io.StringIO()), self.assertRaises(SystemExit) as raised:
            smoke_test.make_parser().parse_args(["capture", "--output", "unused", "--api", "invalid"])
        self.assertEqual(raised.exception.code, 2)

    def test_default_cases_have_offscreen_fixed_clock_captures(self) -> None:
        cases = smoke_test.load_suite(smoke_test.DEFAULT_SUITE)
        for case in cases:
            with self.subTest(case=case["name"]):
                config = smoke_test.load_json(smoke_test.SUITE_DIRECTORY / case["config"])
                self.assertEqual(config["presentation"], "offscreen")
                self.assertEqual(config["clock"], {"mode": "fixed", "step_ns": 16666667})
                self.assertTrue(config["captures"])
                self.assertTrue(all(entry["path"].endswith(".ppm") for entry in config["captures"]))

    def test_suite_fingerprint_tracks_semantic_config_changes(self) -> None:
        with tempfile.TemporaryDirectory() as temporary:
            root = Path(temporary)
            config = root / "config.json"
            suite = root / "suite.json"
            config.write_text('{"captures":[{"frame":1,"path":"frame.ppm"}]}', encoding="utf-8")
            suite.write_text(
                '{"version":1,"cases":[{"name":"case","target":"target","config":"config.json"}]}',
                encoding="utf-8",
            )
            cases = smoke_test.load_suite(suite)
            original = smoke_test.suite_fingerprint(suite, cases)

            config.write_text(
                json.dumps({"captures": [{"frame": 1, "path": "frame.ppm"}]}, indent=2),
                encoding="utf-8",
            )
            self.assertEqual(smoke_test.suite_fingerprint(suite, cases), original)

            config.write_text(
                json.dumps({"captures": [{"frame": 2, "path": "frame.ppm"}]}),
                encoding="utf-8",
            )
            self.assertNotEqual(smoke_test.suite_fingerprint(suite, cases), original)


if __name__ == "__main__":
    unittest.main()
