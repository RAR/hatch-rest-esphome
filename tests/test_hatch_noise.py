"""The sounds the Hatch makes itself (components/hatch_noise/noise_math.h), compiled for the host and checked."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_noise_generator(tmp_path):
    component = ROOT / "esphome/components/hatch_noise"
    executable = tmp_path / "noise_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++17", "-O2", "-Wall", "-Wextra", "-Werror", "-I", str(component),
        str(ROOT / "tests/host/hatch_noise/noise_test.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True, timeout=120)
