"""The device configs as ESPHome resolves them (tests/tools/esphome_config.py): each shipped config is valid, which
means every package fits the config under it and every id that is named exists; and what the firmware's design
relies on in a config is looked up in the resolved structure, where it stands whatever file and line it came from.
(These facts were looked for as lines of text in the YAML files before.)"""
from pathlib import Path
import sys

import pytest

sys.path.insert(0, str(Path(__file__).resolve().parent / "tools"))
from esphome_config import action, entity, lambdas, names, resolved  # noqa: E402

RELEASE = dict(update_unsigned="true")


@pytest.fixture(scope="module")
def release():
    return resolved("hatch-release.yaml", **RELEASE)


@pytest.fixture(scope="module")
def bluetooth():
    return resolved("hatch-release-bluetooth.yaml", **RELEASE)


@pytest.fixture(scope="module")
def example():
    return resolved("hatch-plus-example.yaml")


@pytest.fixture(scope="module")
def gift():
    return resolved("hatch-gift-example.yaml")


@pytest.mark.parametrize("name,subs", [("hatch-release.yaml", RELEASE), ("hatch-release-bluetooth.yaml", RELEASE),
                                       ("hatch-plus-example.yaml", {}), ("hatch-gift-example.yaml", {}),
                                       ("hatch-gen1.yaml", {}), ("hatch-gen1-probe.yaml", {})])
def test_every_shipped_config_is_valid(name, subs):
    """The release image, the Bluetooth build, the example a build of one's own starts from, the config for a
    Hatch that goes to another house, and the two builds for a 1st generation Rest+: ESPHome takes each, with every
    package on top of it and every id found."""
    assert resolved(name, **subs)["esphome"]["name"]


def test_a_release_image_without_a_key_is_refused():
    """Built with no publisher's key and without saying "unsigned", the release config is not valid: an image that
    would install updates without checking who made them cannot be built by leaving something out."""
    with pytest.raises(AssertionError, match="public_key is empty"):
        resolved("hatch-release.yaml")


# ---------- the 1st generation Rest+ (HBRESTPLUS, ESP32-WROVER) ----------
@pytest.fixture(scope="module")
def gen1():
    return resolved("hatch-gen1.yaml")


def _pin(value):
    return value if isinstance(value, int) else value["number"]


# What the 2nd generation's example has that this board cannot: the card's actions.
CARD_ACTIONS = {"media_seek", "library_page", "library_read", "library_fetch", "library_fetch_status",
                "library_fetch_cancel", "recording_begin", "recording_piece", "recording_finish", "recording_cancel"}
# What it has that the example has not: the page's requests for Home Assistant (hatch-plus-web.yaml's, less the card's
# favourites file and the page password, which this build has none of).
PAGE_ACTIONS = {"hatch_request", "hatch_items", "web_show_address"}


def test_the_first_generation_build_runs_on_its_own_16_mb_module(gen1):
    """The older module: 16 MB flash with ESPHome's default two-slot layout (updates over the air with rollback), built
    for every chip revision, the 1.8 V external memory at 40 MHz."""
    chip = gen1["esp32"]
    assert chip["flash_size"] == "16MB" and "partitions" not in chip
    assert chip["framework"]["advanced"]["minimum_chip_revision"] == "0.0"
    assert chip["framework"]["advanced"]["enable_ota_rollback"] is True
    assert gen1["psram"]["mode"] == "quad" and gen1["psram"]["speed"] == "40MHZ"
    assert gen1["esphome"]["build_path"] == "build/hatch-gen1"


def test_the_first_generation_build_drives_the_parts_measured_on_a_unit(gen1):
    """No part of the 2nd generation's that this board does not have (expander, power chip, card, display UART), and the
    1st generation's own where they were measured (docs/rest-plus-gen1-protocol.md)."""
    for absent in ("hatch_expander", "hatch_plus_power", "uart", "update", "hatch_status_led"):
        assert absent not in gen1, absent
    assert all(source["platform"] != "sd_cache" for source in gen1["media_source"])
    # One I2C bus, the original's port 0 on GPIO0/GPIO2, with the clock and the motion sensor on it.
    [bus] = gen1["i2c"]
    assert (_pin(bus["sda"]), _pin(bus["scl"])) == (0, 2)
    assert gen1["hatch_display"]["bus"] == "vk16k33" and gen1["hatch_display"]["address"] == 0x70
    assert gen1["hatch_display"]["i2c_id"] == bus["id"] == gen1["hatch_accelerometer"]["i2c_id"]
    # The top assembly's rail and the amplifier's enable, held high from the start.
    held = {_pin(s["pin"]): s["restore_mode"] for s in gen1["switch"] if s["platform"] == "gpio"}
    assert held == {23: "ALWAYS_ON", 22: "ALWAYS_ON"}
    # The touch ring is the ESP32's touch pad 7; Volume - is read with the power on GPIO36 (hatch_gen1_power: on battery
    # the line rests between the button's level and the power's, where a digital input cannot tell); the other three
    # are key bits.
    touch = entity(gen1, "binary_sensor", id="touch")
    # (pin: GPIO27 in the config; ESPHome gives it as the pad's number.)
    assert touch["platform"] == "esp32_touch" and touch["pin"] == 7 and touch["threshold"] == 1200
    power = gen1["hatch_gen1_power"]
    assert power["volume_down"]["id"] == "btn_volume_down"
    assert all(b.get("id") != "btn_volume_down" and b["platform"] != "gpio" for b in gen1["binary_sensor"])
    # The battery as the original reads it: off at 3.0 V on battery, a wake every hour while off.
    assert power["critical_voltage"] == 3.0 and power["wake_interval"] == "1h"
    assert [power[k]["name"] for k in ("battery_level", "external_power", "charging")] == [
        "Battery", "External Power Present", "Charging"]
    for name, bit in (("btn_volume_up", 2), ("btn_brightness_up", 1), ("btn_brightness_down", 0)):
        assert f"id(clock_display).key({bit})" in lambdas(entity(gen1, "binary_sensor", id=name)["lambda"])
    # The speaker: the same I2S pins, the PT8211's LSB-justified format, both channels; the amplifier plays their
    # difference, so the player's speaker is the one that sends the sound and its negative.
    i2s, differential = gen1["speaker"]
    assert _pin(i2s["i2s_dout_pin"]) == 21 and i2s["i2s_comm_fmt"] == "i2s_lsb" and i2s["channel"] == "stereo"
    assert differential["platform"] == "hatch_differential" and differential["output_speaker"] == i2s["id"]
    [player] = gen1["media_player"]
    assert player["media_pipeline"]["speaker"] == differential["id"]
    # Differential by default; one channel only, as the original drives it, to compare by ear (kept over a restart).
    drive = entity(gen1, "select", id="speaker_drive")
    assert drive["options"] == ["Differential", "Left only", "Right only"] and drive["initial_option"] == "Differential"
    assert drive["restore_value"] is True and f"id({differential['id']}).set_drive(" in lambdas(drive["on_value"])
    [i2s] = gen1["i2s_audio"]
    assert (_pin(i2s["i2s_lrclk_pin"]), _pin(i2s["i2s_bclk_pin"])) == (25, 26)


def test_the_first_generation_build_is_the_same_hatch_as_the_example(gen1, example):
    """The same controller and the same Home Assistant actions as the 2nd generation's example (less the card's), so the
    blueprints and apps work with it; the buttons are the five this Hatch has."""
    assert {a["action"] for a in gen1["api"]["actions"]} == {a["action"] for a in example["api"]["actions"]} - CARD_ACTIONS | PAGE_ACTIONS
    assert [b["name"] for b in gen1["hatch_plus"]["buttons"]] == [
        "touch", "volume_up", "volume_down", "brightness_up", "brightness_down"]
    assert gen1["hatch_plus"]["presets"] == example["hatch_plus"]["presets"]
    assert gen1["hatch_plus"]["stock_interaction"] is True
    # Sounds without a card: the original's own from its flash chip, ones the Hatch makes, and streams; a sound of its
    # own comes back after a restart.
    assert [s["platform"] for s in gen1["media_source"]] == ["hatch_noise", "hatch_stock_sounds", "audio_http", "sendspin"]
    # The original's own sounds, from the flash chip on its HSPI bus as the original wired it; only ever read.
    stock = entity(gen1, "media_source", id="stock_source")
    assert (stock["clk_pin"], stock["mosi_pin"], stock["miso_pin"], stock["cs_pin"]) == (14, 13, 34, 15)
    assert "dump_port" not in stock  # a backup's open port is for a build of the moment, not this one
    # The menu: the first five keep their places (a choice kept from before names the same sound), then the chip's.
    sound = entity(gen1, "select", id="stock_sound")
    assert sound["options"] == ["None", "White Noise", "Pink Noise", "Brown Noise", "Ocean", "Heartbeat", "Water",
                                "Dryer", "Wind", "Rain", "Birds", "Crickets", "Brahms Lullaby", "Twinkle Twinkle",
                                "Rock-a-bye Baby"]
    action = lambdas(sound["set_action"])
    # Each chip sound by its place in the original's list (its download names: 001_heartbeat ... 014_rockabye, with
    # empty places at 008, 012 and 015); the made sounds where the chip has none, or cannot be read.
    for name, track in (("Heartbeat", 0), ("Water", 1), ("Pink Noise", 2), ("Dryer", 3), ("Ocean", 4), ("Wind", 5),
                        ("Rain", 6), ("Birds", 8), ("Crickets", 9), ("Brahms Lullaby", 10), ("Twinkle Twinkle", 12),
                        ("Rock-a-bye Baby", 13)):
        assert f'{{"{name}", "hatch-stock://{track}",' in action, name
    for colour in ("white", "pink", "brown", "ocean"):
        assert f'"hatch-noise://{colour}"' in action
    assert "can_handle" in action
    resume = lambdas(gen1["hatch_plus"]["resume_uri"])
    assert "noise_source" in resume and "stock_source" in resume
    # What this Hatch adds: its lights underneath, the health of the bus to its clock, its battery's own readings, the
    # choice of how its speaker is driven, and the page's timezone.
    internal = {gen1["esphome"]["name"]} | {e["name"] for domain in ("switch", "binary_sensor") for e in gen1[domain]
                                            if e.get("internal")}
    sounds = {x["name"] for x in gen1["hatch_web"]["sounds"]}  # (names of sounds on the page, not entities)
    added = names(gen1) - names(example) - internal - sounds
    assert added == {"Status Lights", "Display Bus Errors", "Button Read Disagreements", "Battery Voltage",
                     "Power Sense Voltage", "Charging", "Power Off", "Speaker Drive", "Time Zone"}, added


def test_the_first_generation_has_the_page_with_its_own_sounds(gen1):
    """The page as the 2nd generation's example package gives it, without a card: the same parts of the Hatch, the
    battery's readings from this board's power component, and in place of the card's sound files the sounds of the
    "Stock Sound" menu, by its names (a favourite that names its stock sound is found by it on the page), each from
    where the menu plays it on a Hatch whose chip was read."""
    import re
    page = gen1["hatch_web"]
    assert "source_id" not in page and not page["starter_ring"] and not page["voice_prompts"] and not page["setup_ap"]
    wanted = {"controller_id": "hatch_controller", "light_id": "night_light", "media_player_id": "player",
              "clock_light_id": "clock_light", "display_id": "clock_display", "display_text_id": "display_text",
              "pulse_strength_id": "pulse_strength", "loop_switch_id": "loop_sound", "clock_switch_id": "show_clock",
              "clock_follow_switch_id": "clock_follows_light", "lock_switch_id": "toddler_lock", "rainbow_switch_id": "rainbow_switch",
              "volume_limit_id": "volume_limit", "restart_reason_id": "restart_reason", "start_count_id": "start_count",
              "time_zone_id": "hatch_web_time_zone"}
    assert {key: page.get(key) for key in wanted} == wanted
    power = gen1["hatch_gen1_power"]
    assert (power["battery_level"]["id"], power["external_power"]["id"], power["charging"]["id"]) == (
        page["battery_id"], page["external_power_id"], page["charging_id"])
    menu = entity(gen1, "select", id="stock_sound")
    table = {name: chip if chip != "nullptr" else made for name, chip, made in re.findall(
        r'\{"([^"]+)", (nullptr|"[^"]+"), (nullptr|"[^"]+")\}', lambdas(menu["set_action"]))}
    sounds = page["sounds"]
    assert [x["name"] for x in sounds] == [o for o in menu["options"] if o != "None"]
    assert {x["name"]: f'"{x["uri"]}"' for x in sounds} == table
    assert [x["name"] for x in sounds if x["kind"] == "music"] == ["Brahms Lullaby", "Twinkle Twinkle", "Rock-a-bye Baby"]
    assert all(x["kind"] in ("basics", "music") for x in sounds)


def test_the_first_generation_probe_is_the_rest_plus_probe_on_a_16_mb_flash():
    probe = resolved("hatch-gen1-probe.yaml")
    assert probe["esp32"]["flash_size"] == "16MB" and "partitions" not in probe["esp32"]
    assert probe["psram"]["speed"] == "40MHZ" and "riot_probe" in probe
    # The Rest+ package: the second I2C bus, looked at and never written.
    assert [(bus["id"], bus["sda"], bus["scl"], bus["scan"]) for bus in probe["i2c"]] == [("bus_b", 13, 23, True)]


# ---------- the page (hatch_web) ----------
def test_the_page_is_given_every_part_of_the_hatch_it_shows(release, example):
    """The page's component is a package on the example config: the example itself has no page, and the release image
    hands the page the light, the player, the card, the clock, the switches and the readings it shows."""
    assert "hatch_web" not in example
    page = release["hatch_web"]
    wanted = {"controller_id": "hatch_controller", "light_id": "night_light", "media_player_id": "player", "source_id": "sd_cache_source",
              "clock_light_id": "clock_light", "display_id": "clock_display", "display_text_id": "display_text",
              "pulse_strength_id": "pulse_strength", "loop_switch_id": "loop_sound", "clock_switch_id": "show_clock",
              "clock_follow_switch_id": "clock_follows_light", "lock_switch_id": "toddler_lock", "rainbow_switch_id": "rainbow_switch",
              "volume_limit_id": "volume_limit", "amplifier_problem_id": "amplifier_problem", "restart_reason_id": "restart_reason",
              "start_count_id": "start_count", "update_id": "firmware_update", "auto_update_id": "auto_update",
              "early_update_id": "early_updates", "update_address_id": "update_address"}
    assert {key: page.get(key) for key in wanted} == wanted
    # The readings the page shows of the power are sensors the package makes for itself, beside Home Assistant's.
    for key in ("battery_id", "external_power_id", "wireless_power_id", "charging_id", "time_zone_id"):
        assert page[key].startswith("hatch_web_"), key
    power = release["hatch_plus_power"]
    assert power["battery_percent"]["id"] == page["battery_id"] and power["external_power_present"]["id"] == page["external_power_id"]
    assert power["wireless_voltage_present"]["id"] == page["wireless_power_id"] and power["charger_charging"]["id"] == page["charging_id"]


def test_the_set_up_wifi_never_closes_for_good(release):
    """ESPHome closes the set-up Wi-Fi when its provisioning window ends; the release image's window is the longest
    the setting holds. (What that number means to the installed ESPHome: tests/test_hatch_web.py.)"""
    assert release["provisioning"] == {"timeout": "4294967295ms"}


def test_travel_mode_is_wired_in_the_release_image(release):
    page = release["hatch_web"]
    assert page["travel_mode"] == {"hatch_plus_power_id": "plus_power_diagnostics", "button_id": "btn_bottom"}
    switch = entity(release, "switch", name="Travel Mode")
    # Kept by the Hatch itself, not by the switch: a restored "off" at a start would end travel mode.
    assert switch["id"] == "travel_mode" and switch["restore_mode"] == "DISABLED"
    assert "set_travel(true)" in lambdas(switch["turn_on_action"]) and "set_travel(false)" in lambdas(switch["turn_off_action"])
    assert entity(release, "light", id="wifi_indicator")["away_id"] == "travel_away"
    # Starting over is as it was: the Rest's ten seconds, and the Rest+'s power button with the bottom button; two
    # presses of the bottom button still show the address when not in travel mode.
    buttons = lambdas(release["binary_sensor"]) + lambdas(release.get("interval")) + lambdas(release.get("script"))
    assert "if (millis() - down >= 10000) { down = 0; id(hatch_web_page).start_over(); }" in buttons
    assert "const bool both = id(btn_bottom).state && held != 0 && now - held < 1500;" in buttons
    assert "id(hatch_web_page).open_setup();" in lambdas(entity(release, "binary_sensor", id="btn_bottom"))


def test_the_config_for_a_hatch_that_goes_to_another_house(gift):
    """It carries nobody's Wi-Fi, offers its set-up Wi-Fi soon, and has the page with a first sign-in."""
    wifi = gift["wifi"]
    assert [n["ssid"] for n in wifi["networks"]] == ["hatch-not-set-up"] and wifi["ap"]["ap_timeout"] == "15s"
    page = gift["hatch_web"]
    assert page["setup_ap"] is True and page["first_login_password"] == "hatchsetup" and "captive_portal" not in gift
    assert "id(hatch_web_page).open_setup();" in lambdas(entity(gift, "binary_sensor", id="btn_bottom"))
    # Chicago's time unless its people choose another on the page: stated for both clocks, so it does not depend on
    # where the image was built (a config that names none takes the zone of the machine that builds it).
    assert {t["id"]: t["timezone"] for t in gift["time"]} == {"ha_time": "CST6CDT,M3.2.0,M11.1.0", "sntp_time": "CST6CDT,M3.2.0,M11.1.0"}


# ---------- the night light ----------
def test_the_night_light_is_the_firmwares_own_and_has_its_select_and_switch(example):
    light = entity(example, "light", id="night_light")
    assert light["platform"] == "hatch_night_light" and light["output_id"] == "night_light_output"
    assert (light["effect_select"]["id"], light["effect_select"]["name"]) == ("light_effect", "Light Effect")
    assert (light["rainbow_switch"]["id"], light["rainbow_switch"]["name"]) == ("rainbow_switch", "Rainbow")
    # The controller asks the light itself which effect plays, and tells it, by number: the select and the switch
    # are what Home Assistant sees of the same thing and are not handed to the controller.
    presets = example["hatch_plus"]["presets"]
    assert presets["night_light_id"] == "night_light_output"
    assert "light_effect_select_id" not in presets and "rainbow_switch_id" not in presets
    assert "hatch_night_light" in example["external_components"][0]["components"]


# ---------- the controller ----------
def test_the_controller_is_given_the_clock_and_the_sensors_it_publishes(example):
    ids = {key: value for key, value in example["hatch_plus"].items() if key.endswith("_id")}
    assert ids == {"light_id": "night_light", "media_player_id": "player", "time_id": "ha_time",
                   "current_favorite_sensor_id": "current_favorite_sensor", "routine_step_sensor_id": "routine_step_sensor",
                   "alarm_snooze_sensor_id": "alarm_snooze_sensor", "alarm_snoozed_sensor_id": "alarm_snoozed_sensor",
                   "schedule_decision_sensor_id": "schedule_decision", "next_schedule_sensor_id": "next_schedule",
                   "next_schedule_name_sensor_id": "next_schedule_name", "turns_off_sensor_id": "turns_off"}
    # The two moments are told as timestamps; the name beside the first is plain text.
    assert entity(example, "text_sensor", id="next_schedule")["device_class"] == "timestamp"
    assert entity(example, "text_sensor", id="turns_off")["device_class"] == "timestamp"
    assert "device_class" not in entity(example, "text_sensor", id="next_schedule_name")


def test_the_player_reports_where_it_is_and_can_be_moved(example):
    seek = action(example, "media_seek")
    assert "id(sd_cache_source).seek(" in lambdas(seek)
    assert {"Media Position", "Media Duration", "Now Playing", "Card Problem"} <= names(example)
    assert "id(sd_cache_source).card_problem()" in lambdas(entity(example, "binary_sensor", name="Card Problem"))
    assert "PositionReporter" in lambdas(example["interval"])


def test_readings_are_told_when_they_change(example):
    """What a timing run on a unit showed to be waste, and was taken out: Home Assistant is told a reading when it
    changes, not every second."""
    motion = example["hatch_accelerometer"]
    filtered = [key for key, value in motion.items() if isinstance(value, dict) and value.get("filters")]
    assert len(filtered) >= 2, filtered
    assert example["logger"]["baud_rate"] == 921600
    # Tried and taken out again, because the timing run showed no gain: the MP3 decoder's memory in internal RAM.
    assert "buffer_memory" not in str(example.get("media_player")) and "buffer_memory" not in str(example.get("speaker"))


# ---------- power ----------
def test_every_report_that_makes_a_silent_failure_visible_is_asked_for(example):
    assert {"Amplifier Problem", "Amplifier Enable Failures", "Charge Temperature Read Failures", "Power Fault Causes",
            "Power Latch", "Sound Task Stuck", "Card Errors", "Card Free Space", "Button Bus Errors", "Button Read Failures",
            "Motion Sensor Part", "Start Count", "Hardware Version", "Charger Reports Charging"} <= names(example)
    power = example["hatch_plus_power"]
    # The card is put away before the unit switches itself off.
    assert "id(sd_cache_source).prepare_power_off();" in lambdas(power["on_before_power_off"])
    # The start counter is written to flash at once: a unit that restarts again and again must still count.
    boot = lambdas(example["esphome"]["on_boot"])
    assert "global_preferences->sync();" in boot and "id(start_count).publish_state(count);" in boot


@pytest.mark.parametrize("which", ["release", "bluetooth", "example", "gift"])
def test_the_power_chip_is_never_programmed_and_the_memory_map_is_left_alone(which, request):
    """Two settings no shipped config may switch on: writing the power chip's permanent memory, and the memory
    layout that the original bootloader does not start."""
    config = request.getfixturevalue(which)
    assert config["hatch_plus_power"]["allow_nvm_programming"] is False
    assert config["esp32"]["framework"]["advanced"]["sram1_as_iram"] is False


# ---------- updates ----------
def test_the_hatch_has_one_updater(release):
    """ESPHome's own update platform is not in the image: nothing looks for updates, or installs one, but the entity
    that checks."""
    assert [u["platform"] for u in release["update"]] == ["hatch_update"]
    updater = release["update"][0]
    assert (updater["id"], updater["name"], updater["update_interval"]) == ("firmware_update", "Firmware", "12h")
    # Nothing in the config makes it look on a schedule of its own, and no second source of firmware is named.
    asked = []

    def walk(node):
        if isinstance(node, dict):
            if "component.update" in node:
                asked.append(node["component.update"])
            for value in node.values():
                walk(value)
        elif isinstance(node, list):
            for value in node:
                walk(value)
    walk(release)
    assert all(a.get("id") != "firmware_update" for a in asked), asked
    assert "firmware_source" not in str(release) and "http_request" not in [u["platform"] for u in release["update"]]


# ---------- the Bluetooth speaker build ----------
def test_the_bluetooth_build_is_the_release_image_with_the_speaker_mode_on_top(bluetooth, release, example):
    assert "hatch_bluetooth" not in example and "hatch_bluetooth" not in release and "hatch_bluetooth" in bluetooth
    mode = bluetooth["hatch_bluetooth"]
    assert mode["name"] == "Hatch" and mode["id"] == "hatch_bt" and mode["timeout"] == "30min"
    # The player has the speaker mode as one more source of sound.
    assert "bluetooth_source" in entity(bluetooth, "media_player", id="player")["media_pipeline"]["sources"]
    assert "bluetooth_source" not in entity(release, "media_player", id="player")["media_pipeline"]["sources"]
    bottom = entity(bluetooth, "binary_sensor", id="btn_bottom")
    # Three quick presses (a hold of three seconds is travel mode's), never a hold; the lock stops the switch.
    presses = [click for click in bottom["on_multi_click"] if "switch_mode()" in lambdas(click)]
    assert len(presses) == 1
    downs = [step for step in presses[0]["timing"] if step["state"] is True]
    assert [(step["min_length"], step["max_length"]) for step in downs] == [("0ms", "600ms")] * 3
    assert "if (!id(hatch_controller).get_child_lock()) id(hatch_bt).switch_mode();" in lambdas(presses[0])
    # While the speaker has the radio: the page leaves the Wi-Fi alone, a firmware on trial waits, the nightly update
    # does not look.
    assert "if (id(hatch_bt).is_bluetooth()) id(hatch_web_page).set_radio_taken(true);" in lambdas(bluetooth["esphome"]["on_boot"])
    everything = lambdas(bluetooth)
    assert "set_network_held(id(hatch_web_page).travel() || id(hatch_web_page).radio_taken())" in everything
    assert "id(hatch_web_page).travel() || id(hatch_web_page).radio_taken()) return;" in everything
