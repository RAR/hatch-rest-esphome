"""The 1st generation Rest+'s battery and power line (components/hatch_gen1_power/power_math.h), compiled for the host
and checked."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_battery_and_power_line(tmp_path):
    component = ROOT / "esphome/components/hatch_gen1_power"
    executable = tmp_path / "power_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++17", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
        "-I", str(component), str(ROOT / "tests/host/hatch_gen1_power/power_test.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True, timeout=120)
