# The firmware's configuration

Guide to `esphome/hatch-plus-example.yaml`, the config the release image is built on (for the Rest+ and the Rest).

- A development example, not a hardware-safety-approved image. Power control is experimental
  ([rest-plus-power.md](rest-plus-power.md)).
- Put `wifi_ssid`, `wifi_password` and a unique `encryption_key` in your own ignored `esphome/secrets.yaml`. Never
  publish rendered configuration, flash backups or device certificates.
- Builds and schema tests need ESPHome 2026.12.2 (`requirements-esphome.txt`); CI uses the same.

## Display

| Entity / action | Behaviour |
|---|---|
| **Clock Display** | on / off / brightness light |
| **Show Clock** | clock, or custom **Display Text**. Text scrolls repeatedly: two-second first and final pause, 500 ms steps |
| `send_text(message)` | scrolls once, then restores the clock or text; settings unchanged. Four glyphs or fewer show for two seconds. In Home Assistant: the ESPHome action ending `_send_text`, with `message: "HELLO"` |

## Buttons and blueprint

Each of the seven buttons emits `esphome.hatch_button` with `device`, `button` and `gesture` (`tap`, `hold`,
`double`, `triple`). Native tap/hold actions stay active.

Step buttons are those whose native `tap` is `volume_up`, `volume_down`, `brightness_up` or `brightness_down`.

| Gesture | Step buttons | Other buttons |
|---|---|---|
| `tap` | one step and the event on each short release, including rapid taps | waits for the multi-click window (default 350 ms after release) |
| `double` | not emitted | waits for the window; native single-tap action not executed |
| `triple` | not emitted | fires on the third release; native single-tap action not executed |
| `hold` | 800 ms; with no explicit hold action, repeats every 150 ms, no extra step on release | 800 ms |

Explicit hold actions are release-only. Scene holds: [below](#on-device-scene-buttons).

Blueprint: import `blueprints/automation/hatch-rest-plus-2/buttons.yaml` (**Hatch Rest+ 2 buttons**).

1. Match the event device name to the config's `${name}` substitution.
2. Assign any of its 28 action sequences.
3. Allow the device to perform Home Assistant actions in its ESPHome integration settings.

The example creates and enables no automation.

The original Rest's touch-ring behaviour is a separate blueprint:
[`hatch-rest/touch-ring-favorites.yaml`](original-rest-firmware.md#touch-ring-blueprint).

## Named presets

Actions `store_preset(index, name)` and `apply_preset(index)` use slots **0–9** (`FAV0`–`FAV9`). In Home Assistant
they carry the device's name, which ends in the last six digits of its address (`hatch-a1b2c3` on the release
image):

```yaml
action: esphome.hatch_a1b2c3_store_preset
data:
  index: 1
  name: Bedtime
```

```yaml
action: esphome.hatch_a1b2c3_apply_preset
data:
  index: 1
```

| | |
|---|---|
| Saved | night light on/off, color and brightness; speaker volume; Stock Sound and Loop Sound; Show Clock; Clock Display on/off and brightness; Display Text |
| Not saved | streaming URLs |
| Store | shows `SAVn`. An empty name uses the slot label |
| Apply | shows the name (or `FAVn`), then the saved clock or text |
| Limits | name up to 32 UTF-8 bytes; Display Text up to 128 bytes |

- Presets persist across reboot; a reboot does not apply one or start playback.
- Store and recall need no Home Assistant or Wi-Fi. Stock audio must be on the SD card.
- Favorite next/previous/play share these slots. Capturing into a named slot keeps its name.
- Toddler Lock is retained.

## On-device scene buttons

Mappings are set in `hatch_plus.buttons`. The example:

```yaml
buttons:
  - name: touch
    tap: next
    hold: stop
  - name: night_light
    tap: night_light
    hold: none
```

- `tap: none` on the touch button disables preset cycling.
- `tap: night_light` gives that button a light of its own, as on the original; `toggle_light` switches the main
  light instead.
- No button saves or deletes favorites in the shipped config: they are kept from the page or Home Assistant.
  `hold: manage_preset` adds that to one button (one only; it requires the `presets` entity references).

| Gesture | Result |
|---|---|
| Short top tap | cycles through occupied slots |
| With `hold: manage_preset`: released after **5 s but before 10 s** | saves to the first empty slot; shows `SAVn` for two seconds, or `FULL` |
| With `hold: manage_preset`: held **10 s** | shows `DELn` while held; releasing deletes the slot current at the 10-second mark, never its name. No scene selected: `NONE` |

Toddler Lock suppresses these.

## Audio

- Selecting a Stock Sound (also reselecting it, or recalling a local preset) disconnects the current Sendspin
  session, paused ones too, turns Loop Sound on and plays the sound repeatedly.
- None disconnects Sendspin and stops playback. Sendspin stays enabled and discoverable.
- A new URI discards older queued requests for that pipeline.
- Repeat mode is kept when switching from Sendspin or the internal playlist to local files.
- Stock sounds use `hatch-library:///Rest_Sounds/wav/...` paths and must already be on the SD card.

Reading the card:

| | |
|---|---|
| `library_page` | lists the sound files on the card |
| `library_read` | one file a piece at a time: base64, at most 3600 bytes a call, read-only |
| Reply size | ESPHome cuts a reply's JSON at 5120 bytes, which limits the entries per `library_page` call |
| `scripts/copy_from_card.py` | copies a sound off the card through Home Assistant; waits while the Hatch plays |

## The Hatch's own web page

Package `hatch-plus-web.yaml`: [web-page.md](web-page.md).

## More entities and actions

| | |
|---|---|
| **Light Effect** (select) | None, Rainbow, Candle, Ocean, Breathing, Aurora, Sunset, Twinkle or With the sound (brightness follows whatever plays, depth by **Pulse Strength**); one plays at a time. The **Rainbow** switch is on while the rainbow is the one |
| **Time Zone** (text sensor, diagnostic) | the timezone in use and where it came from: [Timezone](web-page.md#timezone) |
| **Schedule Decision** (text sensor) | what became of each schedule whose minute came: [the list](web-page.md#with-home-assistant) |
| **Next Schedule** (timestamp), **Next Schedule Name** | when the next schedule starts and the favorite it starts, by the Hatch's own rules: a paused schedule, a skipped start and a wake-up alarm while alarms are off are passed over. Unknown when there is none or the Hatch does not know the time |
| **Turns Off** (timestamp) | when what is on now turns off: the end of a schedule's length, of a favorite's own time or of a timer. Unknown when nothing is set to end |
| **Start Next Schedule**, **Skip Next Schedule** (buttons) | start: the schedule due within the next six hours starts now and ends when it would have (never a wake-up alarm; the action `schedule_start_next`). Skip: the start that Next Schedule shows is left out once |
| **Routine Step** (sensor) | the step of the routine that is on, -1 for none |
| **Alarm Snooze** (sensor) | the minutes a snooze would give the alarm that is on now; 0 when there is none |
| **Alarm Snoozed For** (sensor) | the whole minutes until a snoozed alarm is back, rounded up; 0 when none is snoozed |
| **Travel Mode** (switch, release image) | [travel mode](web-page.md#travel-mode-rest). On takes the Hatch off the Wi-Fi: it is switched off at the Hatch |
| **Firmware** (update, release image), **Automatic Updates**, **Early Updates**, **Update Address**, **Firmware Trial** | [updates](release.md#publish-an-update) |
| `hatch_request`, `hatch_items`, `hatch_stock` | used by the card: [the Hatch's own page](web-page.md#with-home-assistant) |
| `recording_begin`, `recording_piece`, `recording_finish`, `recording_cancel` | a recording onto the card under `/Recordings` in base64 pieces over the ESPHome connection, so the Hatch need not reach Home Assistant; same name rules and limits as the page's upload; nothing is listed until `recording_finish` checks size and CRC-32 |
| `library_fetch`, `library_fetch_status`, `library_fetch_cancel` | a `.mp3` or `.wav` from a plain-http address in the house onto the card under `/Downloaded` |

## Entity metadata

- Battery: battery / % / measurement. Power-presence flags: power. Cache size: data_size / MB / measurement. Raw
  codes: no state class.
- Charge Enable Logic is an electrical level and the wireless icon (`mdi:battery-charging-wireless`) a label:
  neither shows charging current.

## Experimental power and peripheral components

Detail and limits: [rest-plus-power.md](rest-plus-power.md).

| Setting | |
|---|---|
| I²C | GreenPAK and receiver on the shared GPIO13/23 bus; the load expander stays on GPIO0/22. The power schema requires `i2c_id` |
| `allow_control` | off by default; drives the stock load controller and battery management. The main example enables it |
| `allow_nvm_programming` | requires `allow_control`; off in all shipped configs. Leave it off |
| Battery diagnostics | optional battery-report age/acceptance and owner-fault sensors |
| Power-button shutdown | shows OFF, blanks the bottom indicators, then powers off. Wi-Fi goes off only after that succeeds and comes back if shutdown is cancelled |

| Component | What it does | In the main example |
|---|---|---|
| `hatch_accelerometer` | optional DA213 axes, tilt and orientation; `allow_initialization` defaults false (read-only discovery) | enabled, with initialization |
| `hatch_plus_indicator` | the three bottom status lights: [bottom indicator lights](rest-plus-indicators.md) | enabled |
| `hatch_plus_indicator_probe` | read-only register logging; no Home Assistant entities | not enabled |
