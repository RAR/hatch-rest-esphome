# Rest+ 1st generation (HBRESTPLUS)

The first Rest+ (label: MODEL HBRESTPLUS, FCC ID 2AFYZ-HBRESTPLUS). Its firmware here is
[`hatch-gen1.yaml`](../esphome/hatch-gen1.yaml): this project's Hatch (favourites, the touch ring's gestures,
schedules and routines, the night light and its effects, the speaker, the clock, the Child Lock) on the 1st
generation's own parts. It goes on over serial the first time, then over the air. Read all of this before flashing.

## The board is not a 2nd generation one

It was taken to be a 2nd generation board in an older module, and the probe showed otherwise: no expander at 0x58,
no power chip, no card, and a clock of another kind. Every part was then found on a unit and in the original
firmware (3.1.375) ([rest-plus-gen1-protocol.md](rest-plus-gen1-protocol.md)):

| Part | 2nd generation | 1st generation |
|---|---|---|
| Clock | display MCU on UART1 (GPIO27) | **VK16K33** (HT16K33-compatible) at I2C 0x70: digits at RAM bytes 0, 2, 4, 6, colon at byte 8 |
| Volume +, Brightness +, Brightness − | expander | the VK16K33's key scan, register 0x40 bits 2, 1, 0 |
| Volume − | expander | **GPIO36**, pulled to the ground when pressed: read as a voltage, as the line also carries the power (below) |
| Battery, external power | power chip | **GPIO39**: the battery through a divider (× 5/3). **GPIO36**: above 2.65 V on external power, between about 0.6 and 2.6 V on battery, near 0 with Volume − pressed. The charger (a 4057) tells the ESP32 nothing |
| Touch ring | GPIO33 from a touch chip | the ESP32's own **touch pad 7 (GPIO27)**: about 1790 at rest, 185–600 touched |
| Lights underneath | power chip, RGB | four single LEDs on the VK16K33 (RAM byte 0x0A: Wi-Fi, battery, lock, mic) |
| Motion sensor | DA213 behind the expander | DA213 at 0x27 on the ESP32's I2C: **SDA GPIO0, SCL GPIO2** (the original's port 0) |
| Top assembly's rail | – | **GPIO23**, held high (the VK16K33 answers ~600 ms after) |
| Amplifier | enabled by the power chip | HT8691 enabled by **GPIO22**, held high |
| Speaker | I2S 26/25/21 | the same pins, into a **PT8211** (LSB-justified: `i2s_comm_fmt: i2s_lsb`); the amplifier plays the **difference of its two outputs**, so the firmware sends each sound and its negative ([components/hatch_differential](../esphome/components/hatch_differential/differential.h)) |
| Night light | LEDC 5/18/19/4 | the same |
| Sounds | the card | the original's own, on a 16 MB SPI flash chip (MX25L128, JEDEC C2 20 18) on **HSPI: CLK GPIO14, MOSI GPIO13, MISO GPIO34, CS GPIO15**, 10 MHz: a chain of track entries from address 0, each sound 8-bit G.711 µ-law, mono, 8–32 kHz ([components/hatch_stock_sounds](../esphome/components/hatch_stock_sounds/stock_sounds.h)) |
| Reset hole | – | the ESP32's EN line: a restart, nothing the firmware sees |

The original firmware chooses between parts by a board version it keeps (3 on the unit read here). Version 5
boards have an IQS269A touch chip at 0x44 and an amplifier on I2C at 0x5A instead; this firmware does not drive those
(`esphome/iqs_force.h` and [touch-ring-handoff.md](touch-ring-handoff.md) hold what is known of them).

## What the firmware does on it

The same as [the 2nd generation's](rest-plus-2-esphome.md), with these differences:

- **Buttons.** Five: the touch ring (tap: the next favourite; hold: everything off), Volume ±, Brightness ±. There is
  no night-light button and no bottom button.
- **Sounds.** No card: the **Stock Sound** select offers the original's own sounds from the flash chip (Heartbeat,
  Water, Pink Noise, Dryer, Ocean, Wind, Rain, Birds, Crickets, Brahms Lullaby, Twinkle Twinkle, Rock-a-bye Baby:
  names from the original firmware's list of them), and White and Brown Noise, which the chip does not have, made on
  the Hatch ([components/hatch_noise](../esphome/components/hatch_noise/noise_math.h); Pink Noise and Ocean too if the
  chip cannot be read). They loop without Home Assistant or the internet, from favourites and schedules too, and come
  back after a restart. Anything Home Assistant or Music Assistant plays (web streams, Sendspin) plays as on the 2nd
  generation. A favourite can name one by address: `hatch-stock://N` (the original's track N: 0 Heartbeat ... 13
  Rock-a-bye Baby), `hatch-noise://white`, `pink`, `brown`, `ocean`. The chip is only ever read.
- **Speaker Drive.** *Differential* (the default: the sound on one DAC output and its negative on the other, the
  fullest), or *Left only* / *Right only*, as the original drives it.
- **Lights underneath.** "Status Lights": *When tipped* (the default, as the original does on the 2nd generation),
  *Always* or *Off*. Wi-Fi is on with Home Assistant connected and blinks with Wi-Fi alone; lock is on with the Child
  Lock; battery is on while charging and blinks at 20 % or less on battery. Mic stays dark.
- **Battery.** As the original reads it ([components/hatch_gen1_power](../esphome/components/hatch_gen1_power/power_math.h)):
  *Battery* (%: 3.05 V empty, 4.1 V full, averaged over half a minute), *Battery Voltage*, *External Power Present*,
  and *Charging* (an estimate: external power and the battery under 100 %; the charger cannot be read). On battery
  the Hatch turns off at 3.0 V, as the original does, and when both volume buttons are held for 5 s or *Power Off* is
  pressed. Off, it wakes when Volume − is pressed or the power comes back (the ESP32's coprocessor watches the line);
  a timer checks every hour that it did not miss the power, and lets it sleep on if not.
- **Diagnostics.** *Display Bus Errors* and *Button Read Disagreements* count trouble on the bus to the top assembly.
  The bus runs at 100 kHz (the original: 10 kHz); if either counts up, set `i2c_frequency: 10kHz` at the top of the
  config.
- **The page.** The Hatch's own web page at `http://<its address>/` on the same Wi-Fi, as
  [hatch-plus-web.yaml](../esphome/hatch-plus-web.yaml) gives it on the 2nd generation: the light, the sound, the touch
  ring, schedules, the clock, the Child Lock and settings, with the battery's readings. Without a card it offers the
  sounds of the *Stock Sound* menu by the same names (Basics, and the three lullabies under Music), and nothing of a
  card's: no sound files to read, recordings or uploads, nor the Hatch app's favourites. It asks for no sign-in, like
  the 2nd generation's example; set `hatch_web.password` (16 or more letters and digits) for one (user name `hatch`).
- **Not here:** the release image's signed updates, set-up network and travel mode (they depend on the power chip).

## Steps

Set up `.venv-esphome` and `esphome/secrets.yaml` as in [esphome/README.md](../esphome/README.md#build), and wire the
module as in [serial-flashing.md](serial-flashing.md#soldering-to-the-module). The secrets this config reads:
`wifi_ssid`, `wifi_password`, `fallback_ap_password` and `api_encryption_key` (Home Assistant's key, and the key for
updates over the air).

### 1. Look at the chip (reads only)

```sh
.venv-esphome/bin/esptool --port /dev/ttyUSB0 flash-id
```

Expect `ESP32-D0WDQ6` and a 16 MB flash (a GD25Q128).

### 2. Back up (mandatory)

```sh
scripts/backup.sh /dev/ttyUSB0
```

It reads the whole flash twice and never writes. If it prints `STOP` (the chip is locked), do not continue. The
backup is the only way back to Hatch's own firmware and holds the unit's certificates and Wi-Fi: keep it private.

### 3. The firmware

```sh
cd esphome
../.venv-esphome/bin/esphome run hatch-gen1.yaml --device /dev/ttyUSB0
```

The first time over serial (IO0 and IO2 held low at reset for download mode); from then on over the air:

```sh
../.venv-esphome/bin/esphome run hatch-gen1.yaml --device <the Hatch's address>
```

The build keeps ESPHome's 16 MB layout with two firmware slots, so a new firmware that does not start is left for
the one before it. Do not restart the unit (or press the reset hole) in its first minute after an update: a restart
then counts as a failed start and the update is rolled back.

This firmware builds on ESP-IDF 6.1.1, ESPHome 2026.12's default. The 2nd generation's builds stay on 5.5.6
(`hatch_plus_power` needs IDF 5's ADC calibration).

Leave the download-mode leads off IO0 and IO2 once it is flashed. They are the clock's and accelerometer's I²C bus
(SDA GPIO0, SCL GPIO2), and while they are attached both parts drop off it.

#### On the original's bootloader and partition table

Checked on a unit on 2026-12-20. The original's bootloader (ESP-IDF v3.3-beta1) boots this firmware, on ESP-IDF 5.5 and
on 6.1, from the original's own update slots (`ota_0` and `ota_1`, 3 MB each) with its partition table and settings
store left in place. The firmware then updates itself over the air between those two slots. So a unit whose firmware
was swapped without changing the layout (bootloader and table untouched) runs the same as one flashed whole.

This does not mean the swap can be done without opening the Hatch. There is no wireless install for custom firmware.
The only over-the-air update path that accepts an arbitrary URL is driven by an AWS IoT message from Hatch's cloud,
and that message can't be forged — the connection is certificate-pinned. The firmware's other update triggers,
including ones reachable over Bluetooth, fetch from hatchbaby.com addresses built into the firmware and verified by a
pinned certificate, so they can't be pointed at your own image. @mririgoyen first reported this from the stock
firmware ([issue #1](https://github.com/redi2001/hatch-rest-esphome/issues/1#issuecomment-7902874320)); a static
review of 3.1.375 here confirmed the conclusion and corrected the mechanism. The first flash is over serial, which
means opening the unit.

That bootloader has no rollback: ESPHome says "Bootloader too old for OTA rollback". An update that does not start
then needs the unit opened. To get rollback back while keeping the original's table, write only this build's
bootloader over serial (`.esphome/build/hatch-gen1/build/bootloader/bootloader.bin` at 0x1000). It reads the
original's table, and that table's checksum holds.

[`hatch-gen1-bringup.yaml`](../esphome/hatch-gen1-bringup.yaml) is the bring-up firmware the parts were found with
(every segment lit, the RAM walk test, raw key and touch readings); it is the one to go back to for checking a part.

### Going back to Hatch's own firmware

```sh
scripts/restore.sh /dev/ttyUSB0 backups/<mac>_<timestamp>
```
