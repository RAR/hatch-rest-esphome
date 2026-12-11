# Rest+ 1st generation (HBRESTPLUS): an experimental build

**Not run on a unit yet.** This is a build of the release image for the first Rest+ (label: MODEL HBRESTPLUS, FCC ID
2AFYZ-HBRESTPLUS), made from what is known of it, which is little. It goes on over serial, with the unit open. Read
all of this before flashing.

## What is known, and what is assumed

| | |
|---|---|
| Known | the module: an **ESP32-WROVER** (the original one, module FCC ID 2AC7Z-ESP32WROVER), from the FCC filing's internal photos |
| Known | its own firmware is 3.1.x, which does not take an install over Bluetooth ([issue #2](https://github.com/redi2001/hatch-rest-esphome/issues/2) upstream) |
| Assumed | everything else on the board is as on the 2nd generation Rest+: the same pins for the lights, the amplifier, the buttons' expander, the clock, the card and the power controller |
| Not known | the flash size, whether the chip is locked (flash encryption, secure boot), the layout its own firmware uses |

The probe firmware (step 3) is how the assumption is checked before anything depends on it.

The unit's **Bluetooth protocol** (from its stock firmware and the Hatch app) is written up separately in [rest-plus-gen1-protocol.md](rest-plus-gen1-protocol.md): it shares the 2nd gen's BLE service but speaks a different shadow schema, so the repo's Bluetooth flasher does not install here yet. This serial route does.

## What the older module changes

The module's chips were read off the FCC internal photos ([2AFYZ-HBRESTPLUS](https://fccid.io/2AFYZ-HBRESTPLUS),
"EUT - Chip 2 View", shield removed): `ESP32-D0WDQ6`, a `GD25Q128` flash (16 MB) and an `ESP-PSRAM64` (8 MB).

| | 1st gen: ESP32-WROVER | 2nd gen: ESP32-WROVER-E-N16R8 | What the build does |
|---|---|---|---|
| Flash | 16 MB (GD25Q128) | 16 MB | nothing new: the same default 16 MB layout, two firmware slots |
| Chip | ESP32-D0WDQ6, an early revision | ESP32-D0WD-V3 (revision 3) | nothing new: the release image is already built for every revision, with the external-memory workaround the early ones need |
| External memory | 8 MB (ESP-PSRAM64), 1.8 V | 8 MB, 3.3 V | nothing new: the size is read at start, the voltage is set by eFuse/strap, and the speed is 40 MHz in every build |
| Pads | 38, same places | 38 | the wiring in [serial-flashing.md](serial-flashing.md) applies |

So the memory is the same size as the 2nd generation's, and the one real difference is the older silicon, which
the release image already covers. The firmware is about 2 MB and the 16 MB flash holds two copies, so **updates
go over the air with rollback**, exactly as on a 2nd generation unit. The serial route below is only for the
first install (the stock firmware takes neither a Bluetooth nor an over-the-air install).

Confirm the flash is 16 MB with `flash-id` (step 1). If a unit ever reads smaller, see [A smaller flash](#a-smaller-flash).

Configs: [`hatch-gen1.yaml`](../esphome/hatch-gen1.yaml) (the firmware) and
[`hatch-gen1-probe.yaml`](../esphome/hatch-gen1-probe.yaml) (the probe).

## Steps

Set up `.venv-esphome` and `esphome/secrets.yaml` as in [esphome/README.md](../esphome/README.md#build), and wire the
module as in [serial-flashing.md](serial-flashing.md#soldering-to-the-module). Keep the unit on **external power**,
not on its battery, until the probe has shown the board is the one this firmware expects.

### 1. Look at the chip (reads only)

```sh
.venv-esphome/bin/esptool --port /dev/ttyUSB0 flash-id
```

Expect `ESP32-D0WDQ6` and a 16 MB flash, which is what the build assumes (confirmed from the FCC photo). If it
reads smaller, see [A smaller flash](#a-smaller-flash) before flashing.

### 2. Back up (mandatory)

```sh
scripts/backup.sh /dev/ttyUSB0
```

It reads the whole flash twice and never writes. If it prints `STOP` (the chip is locked), do not continue. The
backup is the only way back to Hatch's own firmware and holds the unit's certificates: keep it private. The layout
it prints at the end is the first look anyone has had at the 3.1.x firmware's; it is worth adding to the upstream
issue.

### 3. Probe first

```sh
cd esphome
../.venv-esphome/bin/esphome run hatch-gen1-probe.yaml --device /dev/ttyUSB0
```

The probe needs the Wi-Fi in `secrets.yaml`. Follow [probe-firmware.md](probe-firmware.md) and compare with a 2nd
generation Rest+:

| Check | A 2nd generation Rest+ shows |
|---|---|
| Board variant | RIoT+ |
| Expander | answers at 0x58, ID 0x23 |
| Second I2C bus (GPIO13/23) | 0x10 (power controller) and 0x60 (wireless charging) |
| Display, card, buttons, each light channel | as in the probe's test plan |

If the board answers differently, **stop here**: `hatch-gen1.yaml` would drive pins and a power controller that are
not where it believes. Write down what the probe shows; that is what a port to this board starts from.

### 4. The firmware

```sh
cd esphome
../.venv-esphome/bin/esphome -s release_version <YYYY.MM.DD>-gen1 -s update_unsigned true compile hatch-gen1.yaml
python ../scripts/scan_image.py .esphome/build/hatch-gen1/build/firmware.ota.bin
../.venv-esphome/bin/esptool --port /dev/ttyUSB0 write-flash 0x0 .esphome/build/hatch-gen1/build/firmware.factory.bin
```

`firmware.factory.bin` holds the bootloader, the layout and the firmware, and replaces all of Hatch's own. (On a
2nd generation unit that file is never used; here it is the only way.) Release IO0, reset, and set the Hatch up on
its own Wi-Fi as in [Your Hatch](your-hatch.md).

The power controller and the battery are driven as on a 2nd generation Rest+ ([rest-plus-power.md](rest-plus-power.md)).
Watch the first hours on external power, with the log open
(`esphome logs hatch-gen1.yaml --device /dev/ttyUSB0`), before trusting it on its battery.

### 5. A new version later

Build as in step 4, then write only the firmware, which keeps the settings:

```sh
../.venv-esphome/bin/esptool --port /dev/ttyUSB0 write-flash 0x10000 .esphome/build/hatch-gen1/build/firmware.ota.bin
```

### Going back to Hatch's own firmware

```sh
scripts/restore.sh /dev/ttyUSB0 backups/<mac>_<timestamp>
```

## A smaller flash

The build assumes 16 MB, read from the FCC photo (`GD25Q128`). If a unit ever reports less from `flash-id` (an
early or re-worked board), in `hatch-gen1.yaml` set `flash_size:` to what it reports and add a `partitions:` line
naming a layout that fits. The firmware is about 2 MB; for a two-slot over-the-air layout a slot must hold that
with room to spare, so at 4 MB there is room for only **one** slot (updates over serial, no self-rollback), while
8 MB holds two 3 MB slots. Flash `firmware.factory.bin` once more over serial for the new layout (the settings are
forgotten).
