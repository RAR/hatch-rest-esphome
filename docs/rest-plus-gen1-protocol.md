# Rest+ 1st generation (HBRESTPLUS): the Bluetooth protocol

Notes from the stock firmware image and the Hatch Sleep Android app, toward a first-gen install route that works
over Bluetooth like the 2nd generation's. **Work in progress**: the protocol is now mapped end to end (Wi-Fi
provisioning and the audio/LED pins included), but nothing here has been run against a unit beyond the read-only
reads noted — the on-hardware probe is still the final confirmation. A community teardown has since confirmed the
module, surfaced the board-level audio DAC and display driver, and found a second 16 MB flash chip (see
[Hardware teardown and serial access](#hardware-teardown-and-serial-access)), but still nothing has been flashed.

## Sources

| Source | What it gave |
|---|---|
| `restPlus_DFU_3_1_375.bin` (Hatch's server, `prod/restPlus/`) | the device side: ESP-IDF v4.0.1 app, Feb 2023, project `esp32_tasks`, the UART command table, the shadow keys, the OTA task, the URL it builds |
| Hatch Sleep Android app 6.48.0 (`com.hatchbaby.rest`, decompiled) | the app side: the shadow schema per product, the `rF` structure, the `{"state":{"desired":…}}` envelope |
| A read-only BLE session with the unit | model `Rest Plus`, hardware 3.14, firmware 3.1.375; the `0234` service with all four characteristics; `GCS`/`GVV` answered `E01` |
| A community teardown photo of the board (Rev J) | the physical parts: genuine ESP32-WROVER module, HT16K33 display driver, PT8211 audio DAC, a Li-ion charger, a second 16 MB SPI flash (Winbond W25Q128JV); the serial pad locations |

## The device

Rest+ 1st gen, label HBRESTPLUS, FCC ID 2AFYZ-HBRESTPLUS. Board **ASSY 20-HB1101 Rev J** (© 2019 Hatch Baby).
Module **ESP32-WROVER** (plain ESP32, chip_id 0, min_rev 0) — the teardown confirms it is a genuine Espressif can
(silkscreen `ESP32-WROVER`, FCC 2AC7Z-ESP32WROVER), so its 16 MB boot flash and 8 MB PSRAM are **inside the
module**. Stock firmware 3.1.375 on **ESP-IDF v4.0.1**. The 2nd generation is on 7.1.x / ESP-IDF 5.x; the two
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

This is now confirmed on the **device** side, not just the app side. In `restPlus_DFU_3_1_375.bin`,
`RestPlusInterpretDelta` matches the parent key `rF` (its sibling `bM` is the button mask), then
`processRequestedFirmware` reads `v`, `i` and `u` (the image logs `version = %s` and `immediate = %d`), copying the
URL string inline into the shadow state struct. So the exact keys and nesting above are what the firmware parses,
not an app-only convention.

### How the device installs

A shadow `rF` delta feeds the `OTA_task` and the image is written with stock ESP-IDF `esp_https_ota` /
`esp_ota_ops` into an app slot — not Nordic DFU (the app has a Nordic DFU path too, but that is for its nRF-based
products). The path, traced through the image:

1. `RestPlusInterpretDelta` / `processRequestedFirmware` write `{version, install, url}` into the state struct.
2. `state_act_on_delta` posts a `{type, version, url, install}` request to a 5-deep queue (`OTA_queue_init`,
   16-byte items). The shadow `rF` posts **type 0**; the periodic update check and a local `F` text command post to
   the same queue with **hardcoded** URLs (`restplus.hatchbaby.com/.../udownload?…` and
   `firmware.hatchbaby.com/prod/restPlus/restPlus_DFU_<X>_<Y>_<Z>.bin`).
3. `UpgReset` consumes the queue and branches on the request type — these are **two distinct OTA mechanisms**:
   - **type 0 — firmware** → `ota_arbitrary_firmware` runs stock `esp_https_ota` into the internal app slot
     (`esp_ota_set_boot_partition`; logs `"OTA transaction complete"`), appending `&mac=<MAC>&hw=<hw>`. **This is
     the path a shadow `rF` takes** — the one that matters for installing a custom image.
   - **type 1 — content** → `ota_ext_flash` → `ext_flash_https_ota` writes the board's **external W25Q128 flash**
     (`ext_flash_begin`, `"External flash OK"`) rather than an app slot, appending `&mac=`. The "external flash" in
     these logs is literally that chip (see [Hardware teardown](#hardware-teardown-and-serial-access)).

**Neither path fetches over plain HTTP, unlike the 2nd gen, and both pin the same root.** The firmware path hands
`esp_https_ota` a `cert_pem` of **DigiCert Global Root CA** with no `skip_cert_common_name_check`, so TLS is required
(a non-`https://` URL is rejected) and the **hostname is verified**. The content path (`ext_flash_https_ota`) is the
one with the explicit guards — it aborts with `"Transport is not over HTTPS"` for any non-TLS transport and
`"Server certificate not found in esp_http_client config"` without a cert — and it alone carries a fallback root:

| Order | Root CA | Status | Used by |
|---|---|---|---|
| primary | **DigiCert Global Root CA** | valid to 2031 | both paths |
| fallback ("S3 certificate") | **Baltimore CyberTrust Root** | **expired May 2025** | content path only |

On the content path, a first connection failure logs `"Connection failed - using S3 certificate"` and retries with
the Baltimore root. So for a firmware install the `u` URL must be `https://` on a host whose certificate (a) chains
to **DigiCert Global Root CA** and (b) matches the URL's hostname. The 2nd gen's "point it at the flasher's own HTTP
server on the LAN" move (`flasher/server.py`: `http://<ip>:<port>/fw/<token>.bin`, a plain `ThreadingHTTPServer`
with no TLS) **does not work here**; a first-gen flasher needs a real HTTPS host with a DigiCert-rooted,
name-matching certificate (a self-hosted domain, or an S3/CloudFront URL).

### Why the 2nd gen dropped the HTTPS requirement

The 2nd gen fetches an unsigned image over cleartext HTTP from any URL; the 1st gen refuses both. The move away
from pinned-TLS OTA is the expected direction, for reasons the gen1 image itself illustrates:

- **Pinned root CAs are a field-reliability landmine.** Baking *roots* ties the device's update path to CA
  lifecycles it cannot update: the Baltimore fallback has already expired on-device, and server chains drift
  (`flasher/stock_update.py` even notes Hatch's server omits its intermediate). A device whose hardcoded anchor
  outlives the server's CA choices can lose its own OTA.
- **Authenticity belongs on the image, not the connection.** Pinned TLS means "trust the bytes because you trust
  the pipe." Hatch's newer code adopts signed updates (the ECDSA-P256 signed-manifest design that this repo's
  `hatch_update` component mirrors); once the image is signed the pipe no longer has to be trusted, so plaintext
  fetches from a LAN / self-host / offline source become safe in principle.
- **TLS is comparatively expensive on a WROVER** (mbedTLS handshake heap, CA storage, CPU).

Caveat: the 2nd-gen stock OTA installs an *unsigned* ESPHome image over HTTP (that is exactly what the flasher
relies on), so its low-level `rF`/`WSUP` accept path does **not** enforce the manifest signature — the signed-update
check lives in the app-level update component, not the bootloader. So the 2nd gen did not cleanly trade pinned-TLS
for signatures at this layer; it relaxed the transport and left the stock updater accepting unsigned bytes from any
URL. That gap is what makes the 2nd gen trivially flashable and the 1st gen not.

`deviceInfo` in the shadow reports `"FLASH":{"ID":"%08X"}` and `"PSRAM":{"ID":"%08X","HI":…,"EID":…}` — so the
flash and PSRAM chip IDs (hence the **flash size**, the open question for the ESPHome build) can in principle be
read over BLE, once we can read the shadow.

## Wi-Fi provisioning over BLE — resolved

For a local install the device must first join the computer's network. The app's shadow `wifi` object models only
`Wifi(ssid, bssid)` and the scan list `NetworkImpl(rssi, ssid, bssid, encryption, isJoinNetworkEntry)` — **no
password field in either**. That is not a decompiler gap: **the PSK never goes through the shadow.** The firmware
image settles it — credentials arrive as plain **text commands on characteristic `02340001`** (the same channel the
app drives via `subscribeToUARTCharacteristic`), in the `W` command group:

| Command | Effect (from `update_wifi` @ `400dbcf4`) |
|---|---|
| `WFS<ssid>` | store SSID (NVS key `WFS`, max 31 chars) |
| `WFP<password>` | store password (NVS key `WFP`, max 63 chars), commit, then apply: `esp_wifi_set_mode(STA)` + `esp_wifi_set_config(STA, {ssid,password})` + connect |

The value is just the NUL-terminated remainder of the command after the 3-char prefix — no length/field framing.
**Order matters:** send `WFS` first, then `WFP`, because `WFP` is what triggers the apply (it reads both stored
keys). The top-level text router (`400dcde8`) dispatches on the first letter (`T`/`G`/`S`/`W`/`z`); `W` reaches the
`400dc774` dispatcher that handles `WFS`/`WFP` alongside `TZO`/`TZP` (timezone). The firmware logs
`Setting WiFi configuration SSID %s...PASSWORD %s...` (password shown as `REDACTED`).

So a first-gen flasher provisions Wi-Fi over the text characteristic with two writes — `WFS<ssid>`, then
`WFP<psk>` — not through the shadow. The password crosses BLE in the clear, as on the stock app.

## Pin mapping vs the 2nd generation

Recovered by disassembling `restPlus_DFU_3_1_375.bin` with the repo's tools (`tools/dis.py`, `xr.py`, `q.py`,
`nm.py`; capstone 6 Xtensa) and reading the arguments at the ESP-IDF driver call sites, the same method
[methodology.md](methodology.md) used for the 2nd gen. ESP-IDF here is **4.0.1**, so struct offsets follow the 4.0
headers (the i2c/i2s config layouts differ from 5.x).

### Confirmed on the first real unit — supersedes the image guesses below

A real HBRESTPLUS has now been opened, backed up (full 16 MB internal flash), flashed with ESPHome over UART, and
brought up over OTA. The following is measured on hardware and **corrects several image-era guesses** in the table
further down. Bring-up config: [`esphome/hatch-gen1-bringup.yaml`](../esphome/hatch-gen1-bringup.yaml).

- **Single board, NO GPIO expander.** There is no AW9110B at 0x58 and no second I²C bus — the gen2-derived
  `hatch-gen1.yaml` would drive the wrong hardware. The accelerometer, display and touch are all on one bus.
- **I²C bus = SDA GPIO0, SCL GPIO2, 10 kHz** (not SDA0/SCL22). One bus, ESP-IDF port 0. Devices:
  - `0x27` **DA213 accelerometer** (MiraMEMS), on the always-on rail.
  - `0x70` **VINKA VK16K33** — an **HT16K33-compatible** LED-driver + key-scan IC (not a UART display): it drives
    the 4-digit **7-segment** display *and* scans the button matrix. Init = single command bytes `0x21` (osc on),
    `0xEF` (dim max), `0x81` (display on), then RAM pointer `0x00` + 16 data bytes. Font table is the standard
    7-seg mapping, extracted from the stock image at rodata `0x3f40965e` (`3f 06 5b 4f 66 6d 7d 07 7f 6f` = 0–9).
    **Full RAM map, confirmed on hardware:** the 4 digits are at RAM bytes `0 / 2 / 4 / 6` (left→right), the colon
    at RAM byte `8`, and the **4 status LEDs on the bottom of the unit are at RAM byte `0x0A`** — bit0 = **wifi**,
    bit1 = **battery**, bit2 = **lock**, bit3 = **mic**. Keyscan read = write pointer `0x40`, read 6 bytes.
  - `0x44` **Azoteq IQS269A** = the top **touch ring**. NAKs a blind address probe; only answers inside its RDY
    window (firmware logs "No RDY activity - requesting communication"), RDY/INT on **GPIO33**. Needs the Azoteq
    force-communication handshake — not yet driven.
- **GPIO23 = power-enable for the display + touch rail** (this is the image-era "5th LEDC channel on GPIO23" whose
  function was unknown). Stock `hal_check_restplus_hardware` @ `0x400e1518` drives it via LEDC at 19.5 kHz, duty
  `0xFFF` (100 %) = a steady HIGH, waits ~600 ms, then talks to 0x70. Left as an input, the VK16K33 and IQS269A are
  **dead on the bus** (only the accelerometer answers). This was the single blocker for display + touch.
- **Pins that matched the image guesses, now confirmed on hardware:** night-light LEDs via LEDC **R5 G18 B19 W4**
  (RGBW light working), I²S **BCLK26 / WS25 / DOUT21** into a **PT8211** DAC → **HT8691** Class-D amp → speaker
  (the HT8691 has a shutdown/enable pin still to find before audio works).
- **Button map** (observed on hardware): Vol+ / Bright+ / Bright− = VK16K33 keyscan reg `0x40` bits 2 / 1 / 0;
  Vol− = **GPIO36** direct, active-low (also the RTC/wake pin); touch ring = IQS269A; Reset = countersunk, TBD.
- **No secure boot, no flash encryption** — an unsigned ESPHome image boots and OTAs fine.

Everything from here down is the original image-only analysis (ESP-IDF 4.0.1 disassembly), kept for its evidence
trail; where it conflicts with the list above, the hardware wins.

| Subsystem | 2nd gen (riot) | 1st gen (3.1.375) | Same? | Evidence (1st gen) |
|---|---|---|---|---|
| SoC | ESP32-WROVER-E (D0WD-V3) | ESP32-WROVER (D0WDQ6) | family | image header, module can |
| I2C expander bus | SDA **0**, SCL **22** | SDA **0**, SCL **22** | **yes** | `i2c_param_config` @ `400e0850`: config stores `sda_io=0`, `scl_io=0x16` |
| GPIO expander | AW9110B-type @ 0x58 | same init (writes regs `0x11`,`0x12`; addr byte `0xb2`) | **likely** | the same `i2c_param_config` site, expander register writes right after |
| Display | UART1 **TX 27** | **TX 27** (UART path); clock display driven by **HT16K33** over I²C | see note | `uart_set_pin` @ `4017b53c`: arg `tx = 0x1b`; **teardown** shows a Holtek **HT16K33** I²C LED driver on the SDA 0 / SCL 22 bus — likely the 7-segment clock, a separate path from the UART TX 27, to reconcile on hardware |
| SD card | SDMMC **slot 1** (CLK 14, CMD 15, D0 2) | SDMMC (same `driver/sdmmc_host.c`) | **yes (silicon-fixed)** | `sdmmc_host_*`, slot-width strings; ESP32 slot-1 pins are not remappable |
| Bottom button | GPIO **36** (ADC1) | `36` (`0x24`) referenced in the audio/ADC code | **likely** | repeated `movi 0x24` near `adc1`/sound |
| I2S audio — output device & format | mono, 16-bit, digital class-D amp (MAX98357A-style), no MCLK, no I2C codec | mono, 16-bit, no MCLK, no codec — but output is a **PT8211 I²S DAC** (U10), not a class-D amp | **no** (DAC, not class-D) | image: `renderer_init` callers store bits=`0x10`, channels=`1`, no MCLK/codec strings, `Sound_dispatch_sm_main` amp enable/ramp; **teardown**: `PT8211` marked on U10 |
| I2S audio — BCLK/WS/DOUT pins | **26 / 25 / 21** | **26 / 25 / 21** | **yes** | `renderer_init` @ `400f0f98` loads the `i2s_pin_config_t` from a rodata table at `0x3f42a2ac` = `{26, 25, 21, -1}` (bck, ws, dout, din) before `i2s_set_pin` @ `40172c98` |
| Night-light LEDs (LEDC) | red **5**, green **18**, blue **19**, white **4** | **5 / 18 / 19 / 4** (+ ch4 on **23**) | **yes** | `LED_task_main` @ `400e2258` configures 5 LEDC channels from the array at `0x3ffbfc18`: ch0–3 gpio `5/18/19/4` (same GPIOs and channel order as the 2nd gen), ch4 gpio `23` (1st-gen only) |

On the I2S bus, the first gen configures the same mono, 16-bit stream with no MCLK and no I2C codec register setup,
and gates it with a software amp-enable (`force amp off`, ramp up/down) as the 2nd gen does through expander pin
P1_2. The three pin *numbers* read straight out of the image — **BCLK 26, WS 25, DOUT 21** — the same as the 2nd
gen. The output *device*, though, is **not** the same: the teardown shows a **PT8211** DAC (U10), not the class-D
digital-input amplifier (MAX98357A-style) the image analysis had inferred from the no-MCLK/no-codec signature.
Electrically the I2S wiring and pins are identical, but PT8211 expects an **LSB-justified** I2S format (not the
standard Philips format a MAX98357A uses), so the ESPHome `i2s_audio` output has to be set to match — the one audio
detail where the 1st gen diverges from the 2nd.

So every pin checked is now **identical to the 2nd gen**, read from the image rather than assumed. The two that
`hatch-gen1.yaml` most depends on are resolved: **I2S audio** is `26/25/21` (rodata pin table) and the **night-light
LEDs** are `5/18/19/4` on LEDC channels 0–3 in the same order the 2nd gen uses, so the R/G/B/W mapping carries over.
One difference to watch: the 1st gen configures a **5th LEDC channel on GPIO 23** (channel 4) that the 2nd gen does
not; its function isn't labelled in the image (it accesses the channel array by index, so no string xref) — a
candidate is a separate indicator or a display backlight, to identify on a unit. These are image-derived, not yet
seen driving real pins: the probe (step 3 of [rest-plus-gen1.md](rest-plus-gen1.md)) is still what proves them on
hardware, and GPIO 23 is the one to characterise there.

## Hardware teardown and serial access

A community teardown (board **ASSY 20-HB1101 Rev J**, © 2019 Hatch Baby) confirms the module and fills in the
board-level parts the firmware image can't show:

| Ref | Part | Role | Note |
|---|---|---|---|
| module | **ESP32-WROVER** | SoC + 16 MB boot flash + 8 MB PSRAM | genuine Espressif can (silkscreen, FCC 2AC7Z-ESP32WROVER); flash/PSRAM internal |
| U10 | **PT8211** | 16-bit I²S DAC | audio output stage; wants the **LSB-justified** I²S format, not standard Philips — the ESPHome `i2s_audio` must match |
| near display | **HT16K33** (Holtek) | I²C LED-display driver | the clock display, on SDA 0 / SCL 22; needs its own ESPHome driver |
| U1 | **4057AN** | Li-ion linear charger | not firmware-relevant |
| U8 (below module) | **Winbond W25Q128JV** (`25Q128JVSQ`, 1921) | **16 MB external SPI NOR flash** | the firmware's "external flash" — on a user SPI bus (`spi_bus_add_device`), written by the `ota_ext_flash` content path, **not** the ESP32 boot flash. An `esptool read_flash` of the boot flash will **not** capture it; it needs a separate dump (SOIC-8 clip + `flashrom`, or desolder) before anything is overwritten |

### Serial pads (for the backup / flash route)

The board exposes the WROVER castellations. With the module oriented antenna-left, component side up, the datasheet
pinout maps as:

| Module pin | Signal | Edge, position from antenna end |
|---|---|---|
| 1 | GND | bottom, 1st |
| 2 | 3V3 | bottom, 2nd |
| 3 | EN | bottom, 3rd |
| 35 | TXD0 → adapter RX | top, 4th |
| 34 | RXD0 → adapter TX | top, 5th |
| 25 | IO0 → GND for download | top, 14th |

(GPIO 23 — the 1st-gen-only 5th LEDC channel — is module **pin 37**, top edge, 2nd from the antenna end.) Only a
**3V3 / GND / EN** mix-up can damage the board; TX / RX / IO0 are harmless to swap. Verify pin 1 against the
module's pin-1 dot, confirm GND is continuous with the module can and that 3V3 reads ~3.3 V, before powering.
Simplest safe wiring: leave the board on its own power and connect only GND, TX, RX and IO0 — do **not** feed the
adapter's 3.3 V in; 3.3 V logic only. Then, in order: `flash_id` (confirm comms / size) →
`read_flash 0 0x1000000 <backup>.bin` (back up first) → `get_security_info` (**confirm Secure Boot and Flash
Encryption are off** — an unsigned ESPHome image won't boot otherwise) → flash.

## What a first-gen install route would take

- Reuse the BLE transport and framing (`stock_protocol.py` already does both).
- Add a `desired`-wrapped envelope and the first-gen shadow schema (the two differences from the 2nd-gen route).
- Provision Wi-Fi over the text characteristic: write `WFS<ssid>` then `WFP<psk>` (see "Wi-Fi provisioning" above),
  not through the shadow.
- Keep the `rF` builder as-is (`v`/`i`/`u` are confirmed in the device image).
- **Serve the image over HTTPS, not the 2nd gen's local HTTP server.** The `u` must be an `https://` URL on a host
  whose certificate chains to DigiCert Global Root CA and matches the hostname (see "How the device installs"): a
  self-hosted domain or an S3/CloudFront URL, not `flasher/server.py`'s plain `ThreadingHTTPServer`. This is the
  main structural difference the first-gen flasher adds over the 2nd-gen route.

Risk is unchanged from [rest-plus-gen1.md](rest-plus-gen1.md): the Bluetooth route keeps the stock bootloader and
partition layout, both unknown on this unit, so **a serial backup first is still the only safety net** — the pad map
and sequence are under [Hardware teardown and serial access](#hardware-teardown-and-serial-access). The flash is
16 MB (the WROVER's internal `GD25Q128`), so the ESPHome build uses the default two-slot layout; `flash-id` on a
unit is the confirmation. One caveat the teardown confirms: the board carries a **second 16 MB flash** (Winbond
W25Q128JV, the firmware's "external flash" content store), which a boot-flash dump won't include — so that chip
needs its own dump (SOIC-8 clip + `flashrom`) before anything is overwritten, if its contents are to be preserved.
