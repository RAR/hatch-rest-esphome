"""The Hatch's timezone: who says which (hatch_web/zone_book.h), the clock kept on it and Home Assistant's reports
noticed (hatch_web/zone_clock.h), against ESPHome's own timezone code as installed, and the Scheduler on the nights
the clocks change. What Home Assistant reports is made here the way Home Assistant makes it (aioesphomeapi: the
POSIX rule of an IANA name, taken apart), for every timezone the timezone database has."""
from datetime import datetime, timezone
from pathlib import Path
import shutil
import subprocess
import zoneinfo

import pytest

ROOT = Path(__file__).resolve().parents[1]
WEB = ROOT / "esphome/components/hatch_web"
PLUS = ROOT / "esphome/components/hatch_plus"
# Checked minute by minute against Python's own timezone database (the others only for what must hold of any).
TRUE = ["America/Chicago", "Europe/Berlin", "Australia/Sydney", "Europe/Dublin", "Asia/Kathmandu", "America/St_Johns",
        "Pacific/Auckland", "Asia/Kolkata", "America/Sao_Paulo", "Australia/Lord_Howe", "America/Nuuk", "UTC"]


def reported_header():
    posix_of = pytest.importorskip("aioesphomeapi.timezone").iana_to_posix_tz
    parse = pytest.importorskip("aioesphomeapi.posix_tz").parse_posix_tz
    rule = lambda r: f"{{{r.time_seconds}, {r.day}, {int(r.type)}, {r.month}, {r.week}, {r.day_of_week}}}"
    rows, truth = [], []
    for name in sorted(zoneinfo.available_timezones()):
        text = posix_of(name)
        if not text:
            continue
        tz = parse(text)
        rows.append(f'  {{"{name}", "{text}", {{{tz.std_offset_seconds}, {tz.dst_offset_seconds}, {rule(tz.dst_start)}, {rule(tz.dst_end)}}}}},')
    start = int(datetime(2026, 12, 1, tzinfo=timezone.utc).timestamp())
    for name in TRUE:
        zone = zoneinfo.ZoneInfo(name)
        for epoch in range(start, start + 400 * 86400, 37 * 60):
            t = datetime.fromtimestamp(epoch, zone).timetuple()
            truth.append(f'  {{"{name}", {epoch}, {t.tm_year}, {t.tm_yday}, {t.tm_hour}, {t.tm_min}, {(t.tm_wday + 1) % 7}}},')
    assert len(rows) > 400
    return ("struct Reported { const char *iana; const char *posix; esphome::hatch_web::zones::Tz tz; };\n"
            "static const Reported REPORTED[] = {\n" + "\n".join(rows) + "\n};\n"
            "struct Truth { const char *iana; long long epoch; int year, yday, hour, minute, wday; };\n"
            "static const Truth TRUTH[] = {\n" + "\n".join(truth) + "\n};\n")


def page_zones_header(tmp_path):
    """The page's own list (hatch_web/page/zones.js), as the page would send each entry, with the rule text the page
    makes of it and the places it stands for. Empty without node."""
    node = shutil.which("node")
    rows = []
    if node:
        script = tmp_path / "zones.mjs"
        script.write_text((WEB / "page/zones.js").read_text() +
                          "\nconsole.log(JSON.stringify(ZONES.map((z) => ({ body: zoneBody(z), rule: zoneRule(z), places: z[5].split(' ') }))));\n")
        import json
        for z in json.loads(subprocess.run([node, str(script)], check=True, capture_output=True, text=True).stdout):
            b = z["body"]
            four = lambda v: "{" + ", ".join(str(int(x)) for x in (v or [0, 0, 0, 0])) + "}"
            label = b["label"].encode("unicode_escape").decode().replace('"', '\\"')
            for place in z["places"]:
                rows.append(f'  {{"{label}", {int(b["std"])}, {int(b.get("dst", b["std"]))}, {four(b.get("start"))}, {four(b.get("end"))}, "{z["rule"]}", "{place}"}},')
        assert len(rows) > 40
    return ("struct PageZone { const char *label; int std_s, dst_s; int start[4], end[4]; const char *rule; const char *place; };\n"
            "static const PageZone PAGE_ZONES[] = {\n" + "\n".join(rows) + "\n  {nullptr, 0, 0, {0, 0, 0, 0}, {0, 0, 0, 0}, nullptr, nullptr},\n};\n")


def test_the_timezone_from_every_source_and_on_the_nights_the_clocks_change(tmp_path):
    esphome = pytest.importorskip("esphome")
    json = sorted(ROOT.glob("esphome/.esphome/build/*/managed_components/bblanchon__arduinojson/src/ArduinoJson.h"))
    if not json:
        pytest.skip("build the firmware once: the JSON library comes with a build")
    # ESPHome's own timezone code, as the firmware is built with it; nothing else of ESPHome is on the include path.
    time_dir = Path(esphome.__file__).parent / "components/time"
    inc = tmp_path / "inc/esphome"
    (inc / "components/time").mkdir(parents=True)
    (inc / "core").mkdir()
    for name in ("posix_tz.h", "posix_tz.cpp"):
        shutil.copy(time_dir / name, inc / "components/time" / name)
    # From 2026.12 the UTC arithmetic it uses is ESPHome's core/time_utc.h, defined in core/time.cpp among the rest of
    # the core's time: that file's `internal` part alone is compiled with it.
    sources = [inc / "components/time/posix_tz.cpp"]
    core = time_dir.parent.parent / "core"
    if "esphome/core/time_utc.h" in (time_dir / "posix_tz.h").read_text():
        shutil.copy(core / "time_utc.h", inc / "core/time_utc.h")
        whole = (core / "time.cpp").read_text()
        start, end = whole.index("namespace internal {"), whole.index("}  // namespace internal")
        sources.append(inc / "core/time_utc.cpp")
        sources[-1].write_text('#include "esphome/core/time_utc.h"\n#include <algorithm>\n#include <cstdint>\n'
                               "#include <ctime>\nnamespace esphome {\n" + whole[start:end] + "}  // namespace internal\n}\n")
    (inc / "core/defines.h").write_text("#pragma once\n#define USE_HOST\n#define USE_TIME_TIMEZONE\n")
    (tmp_path / "inc/reported_zones.h").write_text(reported_header() + page_zones_header(tmp_path))
    exe = tmp_path / "zone_test"
    subprocess.run([shutil.which("c++"), "-std=c++20", "-O1", "-Wall", "-Wextra", "-Werror", "-fsanitize=address,undefined",
                    "-Wno-unused-function", "-DHATCH_SCHEDULER_HARNESS_ONLY", "-I", str(tmp_path / "inc"), "-I", str(ROOT), "-I", str(WEB), "-I", str(PLUS),
                    "-I", str(ROOT / "tests/host/hatch_web"), "-I", str(ROOT / "tests/host/hatch_plus"), "-isystem", str(json[0].parent),
                    str(ROOT / "tests/host/hatch_web/zone_test.cpp"), *map(str, sources),
                    str(PLUS / "scheduler.cpp"), str(PLUS / "scheduler_run.cpp"), "-o", str(exe)], check=True)
    out = subprocess.run([str(exe)], check=True, capture_output=True, text=True).stdout
    assert "zones: ok" in out
