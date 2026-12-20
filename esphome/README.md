# ESPHome firmware

- **Release image** (`hatch-release.yaml`): the firmware for the Rest+ and the Rest (2nd gen).
- **Original Rest firmware** (`hatch-rest*.yaml`): the original project's Home Assistant firmware, Rest (2nd gen,
  RIoT) only. **Never put it on a Rest+.** Everything from [Build](#build) down is about it.

## Release image (Rest+ and Rest)

| File | Purpose |
|---|---|
| `hatch-release.yaml` | **the image every Hatch runs**: no secrets, set-up on its own page, signed self-update. [Build and release](../docs/release.md) |
| `hatch-plus-example.yaml` | the firmware itself; the release image is this plus the web package. [Guide](../docs/rest-plus-2-esphome.md) |
| `hatch-plus-web.yaml` | [the Hatch's own page](../docs/web-page.md) |
| `update-key.pub.pem`, `update-key-spare.pub.pem` | the public halves of the update signing keys ([Signed updates](../docs/release.md#signed-updates)) |
| `hatch-bridge-to-release.yaml` | a package for moving a unit whose build has Wi-Fi compiled in onto the release image, keeping its network |
| `hatch-gen1.yaml` | a Rest+ of the 1st generation (HBRESTPLUS): the Hatch of `hatch-plus-example.yaml` on that board's own parts (VK16K33 clock, touch pad, no card: sounds made on the Hatch). First install over serial, then OTA. [Guide](../docs/rest-plus-gen1.md) |
| `hatch-gen1-bringup.yaml`, `hatch-gen1-probe.yaml` | the 1st generation's bring-up firmware (raw parts, walk tests), and the 2nd generation's probe built for that module (which showed the board is not a 2nd generation one) |
| `hatch-gift-example.yaml` | an example of a private build with a set-up password and its own key (a host test reads it) |
| `hatch-plus-development.yaml`, `hatch-plus-power-*.yaml`, `hatch-plus-bluetooth.yaml` | development and probe configs |

## Original Rest firmware

[What it does](../docs/original-rest-firmware.md). First install: [over Bluetooth](../flasher/README.md#after-the-install-wi-fi)
or [over serial](../docs/serial-flashing.md).

| File | Purpose |
|---|---|
| `hatch-rest-base.yaml` | **stock replacement**, shared base, no `external_components` |
| `hatch-rest.yaml` | local build: base + components from `components/` |
| `hatch-rest-builder.yaml` | [ESPHome Builder add-on](#esphome-builder-add-on): base + components pulled from the original project's GitHub release |
| `hatch-riot-probe.yaml` | diagnostic, read-mostly firmware. Read [probe-firmware.md](../docs/probe-firmware.md) **before flashing it** |
| `bluetooth-proxy.yaml` | optional [Bluetooth proxy](#bluetooth-proxy-optional) |
| `riot-plus.yaml` | a package for the probe firmware: adds I2C bus 1 (scan only) on RIoT+ boards |
| `components/riot_probe/` | the probe's component |
| `components/hatch_expander/` | GPIO expander at 0x58 as ESPHome pins (bit-banged I2C) |
| `components/hatch_display/` | clock display: over UART1, or a VK16K33 on I2C (`bus: vk16k33`, 1st generation Rest+) |
| `components/hatch_status_led/` | Wi-Fi / lock status LEDs |
| `components/sd_cache/` | [SD card cache](#sd-card-cache) |
| `components/hatch_gen1_power/` | the 1st generation Rest+'s battery and power line, read as its original firmware does (`power_math.h`): percent, voltage, external power, Volume −, and turning off at a critical battery, woken by the ESP32's coprocessor |
| `components/hatch_stock_sounds/` | media source for the 1st generation Rest+'s own sounds, read (never written) from the SPI flash chip where its original firmware keeps them (`stock_sounds.h`): `hatch-stock://N`, looped |
| `components/hatch_differential/` | speaker stage for the 1st generation Rest+, whose amplifier plays left minus right: mono on the left, its negative on the right (or on one channel only, as the original firmware drives it: `set_drive`) |
| `components/speaker_source/` | ESPHome 2026.9.1's speaker media player, patched for [repeat](#repeat) |
| `secrets.yaml.example` | copy to `secrets.yaml` |

## Build

```sh
python3 -m venv ../.venv-esphome && ../.venv-esphome/bin/pip install esphome==2026.10.0
../.venv-esphome/bin/pip install 'bitstring>=4,<5'
cp secrets.yaml.example secrets.yaml && $EDITOR secrets.yaml
../.venv-esphome/bin/esphome compile hatch-riot-probe.yaml
```

- Flash only after `../scripts/backup.sh` succeeds.
- Without the `bitstring` pin, `scripts/backup.sh` dies at the eFuse step with
  `ImportError: cannot import name 'BitStream' from 'bitstring'` (`esptool` 5.3.x needs it; 5.0.0 removed it).

## ESPHome Builder add-on

[`hatch-rest-builder.yaml`](hatch-rest-builder.yaml) pulls `hatch-rest-base.yaml` and the components from the
original project ([w1ll1am23/hatch-riot-re](https://github.com/w1ll1am23/hatch-riot-re), release v1.5), so the
Builder holds only that file. Changes made in this repository are not in a Builder install.

1. In the Builder's **Secrets**, add `wifi_ssid`, `wifi_password`, `fallback_ap_password` and `api_encryption_key`
   (the same key the device was last flashed with: it secures the API and OTA).
2. Create a device and replace its YAML with `hatch-rest-builder.yaml`. Keep `name: hatch-rest` to adopt a unit
   already on this firmware.
3. **Install → Wirelessly.** Updates keep bootloader rollback.

- **Name:** the device adds the last three MAC bytes (`hatch-rest-a1b2c3`, also its fallback access
  point). If a wireless install can't find it, set `wifi: use_address:` to that name or its IP.
- **Customise:** keys added after `packages:` override the base (`substitutions:`, a `wifi:` block with
  `manual_ip:`).
- **Update:** pinned to release **v1.5**. Change the tag in the package URL (`…/hatch-rest-base.yaml@<ref>`) and in
  `ref:`, or use `main`.
- **First flash over serial:** back up with `../scripts/backup.sh`, then flash `hatch-rest.yaml` or the Builder's
  "Manual download" image.

## Buttons

| Control | Action |
|---|---|
| Volume up / down | Volume |
| Brightness up / down | Night light brightness |
| Night light | Night light on / off |
| Touch ring held, then hold night light | Cycle the night light through the colors (white off); release either to stop |
| Touch ring held, then hold brightness up / down | White light warmer / cooler; release either to stop |
| Touch ring held, then volume up / down | Next / previous file in the [SD card cache](#sd-card-cache) |
| Bottom button, short press | Show the Wi-Fi and toddler lock status LEDs for 30 s |
| Bottom button, held | Authorize [Bluetooth Wi-Fi setup](#wi-fi-setup-over-bluetooth-improv) |

- The toddler lock disables everything except the bottom button.
- Touch the ring first: a button pressed before the ring does its normal action.
- Warmth mixes amber (red + green LEDs) into the one white LED.
- Cached files cycle in file-name order (a hash of the URL).

## SD card cache

The **SD Card Cache** switch (off by default) keeps web audio on the Hatch's SD card.

- **On:** a URL played before plays from the card, starting in about 0.1 s. A new URL streams and is saved while it
  plays; it is kept only if the whole file downloaded.
- **Off:** the card is unmounted and powered down; `sd_cache` only streams.
- Everything goes in `/esphome_cache`. The stock sound library and other files are never written or deleted.
- **SD Cache Used** / **SD Cache Files** show the size. **Clear SD Cache** empties it.
- The stock card had 574 MB free ([card contents](../docs/hardware-map.md#card-contents)).

| Option | Value | Effect |
|---|---|---|
| `max_size_mb` | 400 MB | past this, the least recently played files are deleted |
| `min_free_mb` | 50 MB | always left free on the card |
| `max_file_mb` | 100 MB | larger files, and endless streams, play without being cached |
| `exclude` | text-to-speech URLs | never cached |
| `ignore_query_params` | Home Assistant's `authSig` | ignored when matching: it changes on every request |

- **Slow downloads** (Wi-Fi delivered 30–300 KB/s; a 44.1 kHz stereo WAV needs 176 KB/s): `sd_cache` measures the
  speed for 3 s, plans with 85% of it and buffers up to 2 MB in PSRAM before playing, then rebuffers once if needed.
- **Formats:** the pipeline asks Home Assistant for original media URLs (`format: NONE`), not its FLAC proxy. The
  device decodes MP3, FLAC and WAV; AAC and Ogg Vorbis do not play through Home Assistant media. Music Assistant
  (Sendspin) is unaffected.
- **Mono:** no `resampler` stage. `sd_cache` sends mono as stereo (the I2S speaker plays 16-bit mono at 44.1 kHz at
  half speed). The fallback source `audio_http` does not; it only plays when `sd_cache` is busy.

## Repeat

The **Speaker** media player offers repeat one / off in Home Assistant (media player card or
`media_player.repeat_set`). "All" isn't supported. Repeat resets to off on restart.

- Web audio through `sd_cache` loops without a gap (WAV, FLAC); MP3 may keep about 25–50 ms.
- A loop that has to download the file again (not on the card yet, or cache off) may pause briefly.
- The `audio_http` fallback plays again, with a short gap.

When upgrading ESPHome, re-copy `components/speaker_source/` from the ESPHome release and keep the changes marked
`Hatch:`.

## Bluetooth

### Wi-Fi setup over Bluetooth (Improv)

Built in. When the Hatch can't join Wi-Fi it advertises over Bluetooth; send credentials from the Home Assistant
companion app or [improv-wifi.com](https://www.improv-wifi.com/). **Hold the bottom CONNECT button** to authorize
(lasts one minute). Improv is idle while Wi-Fi is connected. The fallback access point still works.

### Bluetooth proxy (optional)

[`bluetooth-proxy.yaml`](bluetooth-proxy.yaml) makes the Hatch a
[Bluetooth proxy](https://esphome.io/components/bluetooth_proxy/) for Home Assistant, active connections included.
Off by default. Add it as a second package.

Local build (`hatch-rest.yaml`):

```yaml
packages:
  hatch_rest: !include hatch-rest-base.yaml
  bluetooth_proxy: !include bluetooth-proxy.yaml
```

ESPHome Builder (`hatch-rest-builder.yaml`), with the same `@<ref>` as the base package:

```yaml
packages:
  hatch_rest: github://w1ll1am23/hatch-riot-re/esphome/hatch-rest-base.yaml@<ref>
  bluetooth_proxy: github://w1ll1am23/hatch-riot-re/esphome/bluetooth-proxy.yaml@<ref>
```

**Known issue:** with the proxy on, **Music Assistant via Sendspin stutters** (Wi-Fi and Bluetooth share one
2.4 GHz radio; ESPHome 2026.9.1, default scan settings). Cached sounds and Home Assistant media through `sd_cache`
play fine.

Leave the scan settings at ESPHome's defaults. The 1100 ms `interval`/`window` from older proxy guides can drop
Wi-Fi on some access points.
