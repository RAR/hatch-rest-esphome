# Rest+ 1st generation (HBRESTPLUS): the Bluetooth protocol

Notes from the stock firmware image and the Hatch Sleep Android app, toward a first-gen install route that works
over Bluetooth like the 2nd generation's. **Work in progress**; one item (Wi-Fi provisioning) is still open. Nothing
here has been run against a unit beyond the read-only reads noted.

## Sources

| Source | What it gave |
|---|---|
| `restPlus_DFU_3_1_375.bin` (Hatch's server, `prod/restPlus/`) | the device side: ESP-IDF v4.0.1 app, Feb 2023, project `esp32_tasks`, the UART command table, the shadow keys, the OTA task, the URL it builds |
| Hatch Sleep Android app 6.48.0 (`com.hatchbaby.rest`, decompiled) | the app side: the shadow schema per product, the `rF` structure, the `{"state":{"desired":…}}` envelope |
| A read-only BLE session with the unit | model `Rest Plus`, hardware 3.14, firmware 3.1.375; the `0234` service with all four characteristics; `GCS`/`GVV` answered `E01` |

## The device

Rest+ 1st gen, label HBRESTPLUS, FCC ID 2AFYZ-HBRESTPLUS. Module **ESP32-WROVER** (plain ESP32, chip_id 0,
min_rev 0). Stock firmware 3.1.375 on **ESP-IDF v4.0.1**. The 2nd generation is on 7.1.x / ESP-IDF 5.x; the two
are different firmware families that happen to share the BLE service UUID.

## Bluetooth service and characteristics

Service `02340000-5efd-47eb-9c1a-de53f7a2b232` (same UUID as the 2nd generation), four characteristics:

| Characteristic | Properties | Use |
|---|---|---|
| `02340001-…` | write | UART-style **text commands** (notify on `…0002`) |
| `02340002-…` | notify | text replies / streamed status |
| `02340003-…` | write | **JSON device-shadow** writes (notify on `…0004`) |
| `02340004-…` | notify | JSON shadow replies, little-endian framed (`stock_protocol.JsonReplies` decodes it) |

The app also knows `0224…` and `0226…` services for other Hatch products; neither is this device.

### Why the 2nd-gen flasher fails here

The flasher sends the 2nd gen's text commands `GCS` / `GVV` and, for installs, either `WSUP` (a URL command) or
`{"state":{"rF":…}}`. On 3.1.375 the text commands return `E01` and the JSON needs a different wrapper and schema
(below). So `stock_protocol.verdict()` rightly calls it unsupported; a first-gen route is its own thing.

### Text command table (characteristic `02340001`)

Control commands, scanf-style, from the firmware image. Not the install path, but useful and a fingerprint of the
first gen:

`ST%4d%2d%2d%2d%2d%2d` set time · `SV%04x` volume · `Sc%2hx…` / `SC%2hx…` colour · `SI%2hhx` · `SN%2x` ·
`SRTB%4hx` / `SRTE%4hx` routine · `TLC` / `TLL%2x` toddler lock · `TZO` timezone · `SFACTORY`. (The 2nd gen's
`GCS`/`GVV`/`WSUP` are absent.)

## The device shadow (characteristic `02340003`)

The first gen speaks the full **AWS IoT device shadow** as JSON. The app writes it wrapped as:

```json
{ "state": { "desired": { <shadow fields> } } }
```

(serializers in the app: `state` is the outer object, `desired` the inner; the app's `writeBasicShadowPayload`
builds `qnc(state) → nnc(desired) → payload`.) The 2nd gen's `state_rf` route omits the `desired` level — that is
one of the two differences that matter.

### Shadow schema differs by product

The app carries one shadow class per product family. The fields, in order:

| Product | Shadow fields |
|---|---|
| **1st-gen Rest+ / original Rest** | `owned, connected, rssi, lucky, timeZone, deviceInfo, rF, wifi, datetime, isFactory, lastDisconnectReason, color, audio, clock, timer, monitor, buttonMask, isPaused, isPowered, activePresetIndex, activeProgramIndex, presets, programs` |
| 2nd-gen Rest/Rest+ (riot) | `owned, rssi, lucky, timezone, deviceInfo, rF, current, playNext, timer` |
| Restore | `owned, rssi, lucky, timezone, deviceInfo, rF, env, content, restoreClock, color, sound, alarmsDisabled, deviceDefaults, SDContent` |

The first-gen row matches the strings in `restPlus_DFU_3_1_375.bin` (`presets`, `programs`, `isPowered`,
`activePresetIndex`, `restoreClock`, …). So the first gen is the `wifi`/`presets`/`programs` schema, not the 2nd
gen's `current`/`playNext` one — the second difference that matters.

### Firmware request (`rF`) — identical across all generations

```json
"rF": { "v": "<version>", "i": <install, bool>, "u": "<url>" }
```

App model: `FirmwareVersion(url, immediate, mandatory, upgradeVersion)`. `u`=url, `i`=immediate/install,
`v`=version. This is byte-for-byte what the 2nd-gen flasher already builds (`stock_protocol.requested_firmware`),
and what the device image parses. **The install payload itself is not the obstacle.**

### How the device installs

An `OTA_task` downloads the URL over HTTPS and writes it with stock ESP-IDF `esp_ota_ops` into an app slot — not
Nordic DFU (the app has a Nordic DFU path too, but that is for its nRF-based products). The URL the firmware builds
for itself is `https://firmware.hatchbaby.com/prod/restPlus/restPlus_DFU_<X>_<Y>_<Z>.bin`. For a local install the
`u` points at the flasher's own HTTP server instead, exactly as the 2nd-gen route does.

`deviceInfo` in the shadow reports `"FLASH":{"ID":"%08X"}` and `"PSRAM":{"ID":"%08X","HI":…,"EID":…}` — so the
flash and PSRAM chip IDs (hence the **flash size**, the open question for the ESPHome build) can in principle be
read over BLE, once we can read the shadow.

## Open item: Wi-Fi provisioning over BLE

For a local install the device must first join the computer's network. The shadow has a `wifi` object, but the
model the app exposes there is `Wifi(ssid, bssid)` and the scan list is
`NetworkImpl(rssi, ssid, bssid, encryption, isJoinNetworkEntry)` — **no password field in either**. So the PSK is
delivered some other way (a richer `desired.wifi` object, a dedicated write, or the text channel). That code is in
the app's `BleDeviceConnectionManager.kt` (`waitForWifiResult`, `subscribeToUARTCharacteristic`), which the
decompiler could not reconstruct cleanly. Resolving this is the next step; options:

1. Re-decompile that one class with `--show-bad-code` / from smali, or try a different app version.
2. Sniff a real provisioning with the Hatch app (HCI snoop log on Android), the surest answer.

## Pin mapping vs the 2nd generation

Recovered by disassembling `restPlus_DFU_3_1_375.bin` with the repo's tools (`tools/dis.py`, `xr.py`, `q.py`,
`nm.py`; capstone 6 Xtensa) and reading the arguments at the ESP-IDF driver call sites, the same method
[methodology.md](methodology.md) used for the 2nd gen. ESP-IDF here is **4.0.1**, so struct offsets follow the 4.0
headers (the i2c/i2s config layouts differ from 5.x).

| Subsystem | 2nd gen (riot) | 1st gen (3.1.375) | Same? | Evidence (1st gen) |
|---|---|---|---|---|
| SoC | ESP32-WROVER-E (D0WD-V3) | ESP32-WROVER (D0WDQ6) | family | image header, module can |
| I2C expander bus | SDA **0**, SCL **22** | SDA **0**, SCL **22** | **yes** | `i2c_param_config` @ `400e0850`: config stores `sda_io=0`, `scl_io=0x16` |
| GPIO expander | AW9110B-type @ 0x58 | same init (writes regs `0x11`,`0x12`; addr byte `0xb2`) | **likely** | the same `i2c_param_config` site, expander register writes right after |
| Display | UART1 **TX 27** | **TX 27** | **yes** | `uart_set_pin` @ `4017b53c`: arg `tx = 0x1b` |
| SD card | SDMMC **slot 1** (CLK 14, CMD 15, D0 2) | SDMMC (same `driver/sdmmc_host.c`) | **yes (silicon-fixed)** | `sdmmc_host_*`, slot-width strings; ESP32 slot-1 pins are not remappable |
| Bottom button | GPIO **36** (ADC1) | `36` (`0x24`) referenced in the audio/ADC code | **likely** | repeated `movi 0x24` near `adc1`/sound |
| I2S audio — amp type & format | mono, 16-bit, digital class-D (no MCLK, no I2C codec), software amp-enable | **same**: mono, 16-bit, no MCLK, no codec, "force amp off" enable | **yes** | `renderer_init` callers store bits=`0x10`, channels=`1`; no MCLK/codec strings; `Sound_dispatch_sm_main` has amp enable/ramp |
| I2S audio — BCLK/WS/DOUT pins | **26 / 25 / 21** | **not yet confirmed** | ? | `i2s_set_pin` @ `40172c98`, pin struct at `a1+0x38` did not read cleanly |
| Night-light LEDs (LEDC) | red **5**, green **18**, blue **19**, white **4** | **not yet confirmed** | ? | `ledc_channel_config` @ `4017525c`; pins set behind `LED_task` helpers |

On the I2S bus specifically, the first gen is **looking for the same thing**: it configures the same mono, 16-bit
digital audio stream with no MCLK and no I2C codec register setup — the signature of the same class-D
digital-input amplifier (MAX98357A-style) the 2nd gen uses — and gates it with a software amp-enable (`force amp
off`, ramp up/down) as the 2nd gen does through expander pin P1_2. Only the three remappable pin *numbers*
(BCLK/WS/DOUT) are still unconfirmed; the amplifier and the stream format it expects are the same.

So every pin checked so far is **identical**, and the board architecture is the same part for part (same expander,
same SDMMC slot, same display UART, parallel `hal_check_restplus_hardware` / `hal_check_riot_hardware`). The two
that `hatch-gen1.yaml` most depends on — **I2S audio and the night-light LED channels** — are not yet pinned down;
they are routed through the GPIO matrix, so they *could* differ, and confirming them is the remaining disassembly
work (resolve the `i2s_set_pin` pin-config pointer; follow `LED_task` into its `ledc_channel_config` helper). Until
then, treat the sound and light pins in `hatch-gen1.yaml` as assumed, not verified — the probe (step 3 of
[rest-plus-gen1.md](rest-plus-gen1.md)) is what proves them on a real unit.

## What a first-gen install route would take

- Reuse the BLE transport and framing (`stock_protocol.py` already does both).
- Add a `desired`-wrapped envelope and the first-gen shadow schema (the two differences from the 2nd-gen route).
- Add Wi-Fi provisioning once the item above is settled.
- Keep the `rF` builder as-is.

Risk is unchanged from [rest-plus-gen1.md](rest-plus-gen1.md): the Bluetooth route keeps the stock bootloader and
partition layout, both unknown on this unit, and there is no serial backup, so **a serial backup first is still the
only safety net**. The flash is 16 MB (`GD25Q128`, read off the FCC photo), so the ESPHome build uses the default
two-slot layout; `flash-id` on a unit is the confirmation.
