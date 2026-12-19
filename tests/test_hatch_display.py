"""Compile and run the real display component against a timed UART fixture."""
from pathlib import Path
import shutil
import subprocess

ROOT = Path(__file__).resolve().parents[1]


def test_display_scrolling(tmp_path):
    host = ROOT / "tests/host/display"
    component = ROOT / "esphome/components/hatch_display"
    executable = tmp_path / "display_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror",
        "-I", str(host), "-I", str(component), str(host / "scroll_test.cpp"),
        str(component / "hatch_display.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)


def test_display_vk16k33(tmp_path):
    """The 1st generation Rest+'s clock: the same display logic driving a VK16K33 over I2C (bus: vk16k33), with the
    lights underneath and the key scan that chip also carries."""
    host = ROOT / "tests/host/display_vk16k33"
    component = ROOT / "esphome/components/hatch_display"
    executable = tmp_path / "vk16k33_test"
    subprocess.run([
        shutil.which("c++"), "-std=c++17", "-Wall", "-Wextra", "-Werror", "-DUSE_HATCH_DISPLAY_VK16K33",
        "-I", str(host), "-I", str(component), str(host / "vk16k33_test.cpp"),
        str(component / "hatch_display.cpp"), "-o", str(executable),
    ], check=True)
    subprocess.run([str(executable)], check=True)
