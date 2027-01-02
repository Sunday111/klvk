"""Run with python3 diagnostics/target_test.py ../../build/bin/klvk_render_to_texture_example."""

import json
from pathlib import Path
import subprocess
import sys
import tempfile


def check(directory, name, frame, width, height):
    path, = directory.glob(f"{name}-{frame}-*.rgba")
    _, _, x, y = path.stem.split("-")
    data = path.read_bytes()
    assert len(data) == width * height * 4
    assert data[3::4] == bytes([255]) * (width * height), path
    rgb = bytes(value for i, value in enumerate(data) if i % 4 != 3)

    def probe(x):
        start = (height // 2 * width + x) * 3
        return rgb[start:start + 3]

    green, red, black = bytes([0, 255, 0]), bytes([255, 0, 0]), bytes(3)
    assert probe(width // 2) == green, path
    assert probe(width * 3 // 4) == red, path
    assert probe(width // 8) == (green if frame % 2 else black), path
    header, size, scale, pixels = (directory / f"{frame}.ppm").read_bytes().split(b"\n", 3)
    assert (header, size, scale) == (b"P6", b"320 240", b"255")
    for row in range(height):
        start = ((row + int(y)) * 320 + int(x)) * 3
        assert pixels[start:start + width * 3] == rgb[row * width * 3:(row + 1) * width * 3], (path, row)
    window = b"".join(pixels[3 * (row * 320 + 16):3 * (row * 320 + 146)] for row in range(200, 224))
    assert sum(value > 100 for value in window) > 240, path

    reference = 30 if name == "A" else 60
    for row in range(16):
        for col in range(20):
            source = 4 * ((row + 1) * width + col + 2)
            expected = 3 * ((row + reference) * 320 + 210 + col)
            assert data[source + 2] == pixels[expected + 2], (path, row, col)

    def glyph(x):
        mask = bytes(data[(row * width + col) * 4 + 2] for row in range(19) for col in range(x, x + 10))
        assert sum(value > 100 for value in mask) > 10, path
        return mask

    return glyph(2), glyph(12), window


def run(binary, api, directory):
    config = directory / "run.json"
    config.write_text(json.dumps({
        "version": 2,
        "presentation": "offscreen",
        "size": [320, 240],
        "clock": {"mode": "fixed", "step_ns": 16666667},
        "captures": [{"frame": n, "path": str(directory / f"{n}.ppm"), "include_ui": True}
                     for n in range(1, 5)],
        "exit": {"after_last_capture": True},
        "application": {"show_targets": True, "target_directory": str(directory)},
    }))
    subprocess.run([binary, "--klvk", "run", config, "--api", api], check=True)
    labels = {n: check(directory, "A", n, 160, 80) for n in range(1, 5)}
    letters, digits, windows = zip(*labels.values())
    assert len(set(letters)) == len(set(windows)) == 1
    assert len(set(digits)) == 4
    others = {n: check(directory, "B", n, 128 if n == 1 else 144, 72) for n in (1, 3, 4)}
    for n, (letter, digit, _) in others.items():
        assert letter == others[1][0] and letter != letters[0]
        assert digit == labels[n][1]
    assert len(list(directory.glob("*.rgba"))) == 7
    images = [(directory / f"{n}.ppm").read_bytes() for n in range(1, 5)]
    assert bytes([0, 255, 0]) * 30 not in images[1][-320 * 120 * 3:]
    settings = json.loads(config.read_text())
    del settings["application"]["target_directory"]
    for shot in settings["captures"]:
        shot["path"] = str(directory / f"normal-{shot['frame']}.ppm")
    config.write_text(json.dumps(settings))
    subprocess.run([binary, "--klvk", "run", config, "--api", api], check=True)
    for index, original in enumerate(images, 1):
        assert original == (directory / f"normal-{index}.ppm").read_bytes()
    print(api, "passed")


if __name__ == "__main__":
    for backend in ("vulkan", "opengl"):
        with tempfile.TemporaryDirectory() as folder:
            run(sys.argv[1], backend, Path(folder))
