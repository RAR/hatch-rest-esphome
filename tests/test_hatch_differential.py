"""The 1st generation Rest+'s speaker plays left minus right (components/hatch_differential/differential.h), compiled
for the host and checked."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_differential_frames(tmp_path):
    component = ROOT / "esphome/components/hatch_differential"
    executable = tmp_path / "differential_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I", str(component), str(ROOT / "tests/host/hatch_differential/differential_test.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True, timeout=120)
