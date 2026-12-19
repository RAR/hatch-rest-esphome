# Handoff: Hatch Rest+ gen1 (HBRESTPLUS) — IQS269A touch ring bring-up

**Goal:** get the top **touch ring** working in the open ESPHome firmware. Everything else on the unit
(display, status LEDs, buttons, LEDs, Wi-Fi/OTA) already works and is verified. Touch is the one blocked
subsystem. Audio is separately parked (see end).

> **FOLLOW-UP (2026-12-19) — read [touch-ring-findings.md](touch-ring-findings.md) first.**
> The top hypothesis is answered: the touch helpers use I²C **port 0** (same GPIO0/2 bus), and there is no
> second bus. The IQS269A `ts_init` path is only reached when the board info byte is 5; for this board
> (version 3) the firmware instead runs `Touch_input`, which uses the **ESP32 capacitive touch pad channel
> 7 = GPIO27**. A GPIO27 `esp32_touch` diagnostic is already in the working-tree YAML (unflashed).

## The one-line problem
The Azoteq **IQS269A** touch controller is **completely silent**: it never ACKs I²C and its RDY line never
moves. A full I²C bus scan on GPIO0/SDA + GPIO2/SCL shows **only `0x27` (DA213 accel) and `0x70` (VK16K33
display)** — plain *and* while forcing an Azoteq comms window. The firmware-side handshake has been fully built
and ruled out as the cause; the chip just isn't answering on the bus we're scanning.

## TOP HYPOTHESIS to investigate first
**The stock firmware may drive the IQS269A on a DIFFERENT I²C bus (different SDA/SCL pins, or a 2nd I²C port,
or bit-banged) than the GPIO0/2 bus the accel+display live on.** If so, the ring chip would never appear on our
bus0 scan no matter what. This was never actually confirmed — our "single bus GPIO0/2" belief came from
`hal_check_restplus_hardware` (which only talks to the display at 0x70). **Verify exactly which pins/port the
stock touch read/write helpers use.**

Concretely, in the disassembly:
- Touch I²C **write helper = FUNC `0x400f3520`**, **read helper ≈ `0x400f35b0`**. They call
  `i2c_master_cmd_begin` (`0x4017210c`) with a PORT argument — **find what port number is passed, and trace
  how that port was configured** (`i2c_param_config` / `i2c_driver_install`) to learn its SDA/SCL **GPIO pins**
  and whether it's hardware port 0 or 1. If the touch port's pins ≠ GPIO0/2, that's the answer: reconfigure the
  ESPHome scan on those pins and the chip should appear (expect product reg `0x00` == `0x4F`).
- The touch init `ts_init` = FUNC **`0x400f336c`**; it calls `iqs269_begin(addr=0x44, rdy_gpio=33)` at
  `0x400f33c3`. Check whether a DIFFERENT i2c bus handle/port is set up in or before ts_init vs the one
  `hal_check` used for the display.

## Other hypotheses (if the bus/pins turn out to be GPIO0/2 after all)
1. **Wrong I²C address.** We decoded `0x44` (write byte `0x88`) from `__i2c_master_write_slave` @`0x400f3520`
   (`movi a11, 0x88`). Re-confirm; scan found nothing else 0x08–0x77.
2. **Power rail.** Subagent found **GPIO22** is driven OUTPUT+HIGH at boot by the `GPIO_write` task
   (body `0x400e11e0`, created from app_main via `0x400e135c`) and cut LOW with the display rail **GPIO23** in
   `state_shutdown`/`state_reset`/dereg. We now hold **GPIO22 high (readback confirmed =1) and GPIO23 high**
   (display works). Chip still silent → GPIO22 may not be the touch rail, or there's an additional gate. Look
   for any OTHER pin/LEDC/PMIC-write that gates sensor power, especially one asserted only after a delay.
3. **Reset / MCLR.** No reset GPIO was found in the touch path (only RDY=GPIO33 is configured). Re-check for a
   chip reset tied to a pin or to EN.
4. **Hardware fault / cold joint** on the main board (least likely to be worth chasing first).

## What's CONFIRMED working (don't re-investigate)
- **GPIO33 = RDY**, active-low. It's also an ESP32 **32.768 kHz-crystal pad (XTAL_32K)** — must disable the 32k
  osc + `rtc_gpio_deinit` to use it digitally. After that, **digital control of GPIO33 is confirmed** (loopback
  drive0=0/drive1=1 using `GPIO_MODE_INPUT_OUTPUT` — note `GPIO_MODE_OUTPUT` disables the input buffer so
  readback is a trap and always 0). Helper code: `esphome/iqs_force.h` (`init_rdy_pin` / `force_comms` /
  `wait_ready` / `pad_loopback_ok`).
- Force-comms routine was mirrored from stock `0x400f3898` (pulse RDY low as output, release to input, poll for
  device-driven low). Device never responds → consistent with "chip not on this bus / unpowered".
- Full protocol decoded: product reg `0x00`==`0x4F`, software reg `0x01`==`0x03`, auto-tune-done = poll reg
  `0x02` bit `0x08`. `iqs269_begin` @`0x400f3914`, `waitForReady` @`0x400f36d4`, `checkProductNum` @`0x400f3718`.

## Tools & pointers
- **Device:** `hatch-gen1-bringup` at **10.75.0.185** (ESPHome API; OTA over Wi-Fi). ESPHome venv:
  `/Users/rar/hatch/.venv-esphome/bin/esphome`. Build/flash:
  `cd /Users/rar/hatch/esphome && ../.venv-esphome/bin/esphome compile hatch-gen1-bringup.yaml &&
  ../.venv-esphome/bin/esphome upload hatch-gen1-bringup.yaml --device 10.75.0.185`
  Logs: `... logs hatch-gen1-bringup.yaml --device 10.75.0.185` (device reboots ~8 s after OTA; wait before
  capturing). **OTA-rollback gotcha:** don't power-cycle within 60 s of an OTA or it reverts.
- **Config:** `esphome/hatch-gen1-bringup.yaml` (the live `interval:` block has the current touch diagnostic —
  right now a full-bus scan). Secrets in `esphome/secrets.yaml` (gitignored; Wi-Fi "Hamkins-IOT").
- **Disassembly:** plain-text listing `work/gen1-listing.txt` (~15 MB, greppable; `ADDR: instr`, functions
  `==== FUNC <addr>`, string loads annotated `; =0xADDR "str"`). Helper:
  `PYTHONSAFEPATH=1 .venv/bin/python tools/q.py work/gen1-listing.txt.xr {byname|callers|dump|ctx} ADDR`.
- **Stock full flash backup:** `firmware/restplus_internal_16MB.bin` (gitignored). Touch source is
  `../tasks/Touch_Buttons/Button_handler.c`; touch task is `vTouchHandlingImprvTask` (entry `0x400f2f30`).
- **Known IDF addrs:** gpio_set_direction `0x401706cc` (mode 2=OUT,1=IN), gpio_set_level `0x40170548`,
  gpio_get_level `0x40170608`, gpio_config `0x401707e4`; i2c: cmd_link_create `0x40171d9c`, start `0x40171dd8`,
  write_byte `0x40171f24`, read_byte `0x40171f94`, stop `0x40171e2c`, cmd_begin `0x4017210c`,
  cmd_link_delete `0x40171db0`, i2c_master_read `0x40172040`. vTaskDelay `0x40095a84`.

## Suggested first move for the digging agent
1. From `0x400f3520` / `0x400f35b0`, extract the **port number** passed to `i2c_master_cmd_begin`.
2. Grep the image for `i2c_param_config` / `i2c_driver_install` calls; find the one for that port and read its
   config struct to get **SDA/SCL GPIO numbers** for the touch bus.
3. If pins ≠ GPIO0/2: add a second ESPHome `i2c:` bus on those pins and scan → the IQS269A (0x44) should ACK.
   Then the existing `iqs_force.h` RDY handshake + read loop should return product `0x4F`.

## Audio (separate, parked)
Amp enable is **I²C, not a GPIO**: `hal_set_amp` @`0x400e1394` does a read-modify-write of **register 2 on an
I²C device at 0x5A** (older rev 0x5B). 0x5A doesn't ACK at boot → amp powered on-demand via an enable not yet
found. Needs a user present to verify sound. Same "is it even on GPIO0/2?" question may apply here too.

## Git state
Pushed: `f96902c` on `origin/rest-plus-gen1` (display + LED + protocol doc). The touch-driver WIP
(`esphome/iqs_force.h` + bring-up yaml edits) is **uncommitted** on purpose until comms actually work.
