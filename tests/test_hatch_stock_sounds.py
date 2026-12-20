"""The 1st generation Rest+'s own sounds in its flash chip (components/hatch_stock_sounds/stock_sounds.h): the table,
the decoder against the original's, and the resampler, compiled for the host and checked."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_stock_sounds(tmp_path):
    component = ROOT / "esphome/components/hatch_stock_sounds"
    executable = tmp_path / "stock_sounds_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I", str(component), str(ROOT / "tests/host/hatch_stock_sounds/stock_sounds_test.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True, timeout=120)
