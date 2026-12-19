# Touch ring — I²C-port and hardware-version findings

**Date:** 2026-12-19 · **Status:** static analysis of the stock image only; **nothing compiled, flashed or
tested on hardware**. Follow-up to [touch-ring-handoff.md](touch-ring-handoff.md).

## TL;DR

1. **The "touch is on a different I²C bus" hypothesis is dead.** Both IQS269A helpers pass **port 0** to
   `i2c_master_cmd_begin`, and the only two `i2c_param_config` call sites in the whole image configure port 0.
   On this unit that is SDA GPIO0 / SCL GPIO2 — the same bus as the accelerometer and the VK16K33 display.
   There is no second I²C driver/port anywhere in the app.
2. **The IQS269A path is gated on a hardware-version byte.** `ts_init` (which talks to the IQS269A at 0x44 on
   GPIO33) has exactly one caller, reached **only when the board-info byte at `0x3ffbfe19` == 5**.
3. **For hardware version 3/4, the firmware starts a different touch task: `Touch_input` (0x400df63c), which
   uses the ESP32's own capacitive touch pad, channel 7 = GPIO27.** That is very likely the actual top touch
   path on this unit. The IQS269A driver exists in the same firmware for the version-5 board variant.
4. The working tree now contains a small, validated-but-unbuilt `esp32_touch` diagnostic on GPIO27 (see
   [Proposed test](#proposed-test-not-yet-run)). The next agent should compile/flash that and touch the ring.

## 1. The I²C port question — answered: port 0, GPIO0/2

`__i2c_master_write_slave` @ `0x400f3520` (address byte `0x88` = 0x44 << 1):

```
400f3533: movi a11, 0x88        ; write address
...
400f356d: l32r a12, . =0x1388   ; 1000 ms timeout
400f3570: mov.n a11, a6         ; cmd link
400f3572: movi.n a10, 0         ; <-- PORT 0
400f3574: l32r a8, . 0x4017210c ; i2c_master_cmd_begin
400f3577: callx8 a8
```

`__i2c_master_read_slave` @ `0x400f35b0` does the same (`movi.n a10, 0` at `0x400f362a` before the same call).

`i2c_param_config` (0x40171968) has **only two callers**:

| Caller | Where | i2c_config_t (IDF 4.0.1 layout) |
|---|---|---|
| `hal_check_restplus_hardware` 0x400e1518 | 0x400e15a6 | mode=1 master, **sda=0**, sda_pullup=0, **scl=2**, scl_pullup=0, clk=0x2710 (10 kHz) |
| 0x400e0850 (called from GPIO task 0x400e11e0 at 0x400e1234) | 0x400e0881 | mode=1, sda=0, sda_pullup=0, **scl=22 when board byte==5 else 2**, scl_pullup=0, clk=0x2710 |

Both also call `i2c_driver_install` with port 0 (0x400e15c1 and 0x400e089c); those are the only two
`i2c_driver_install` callers. There is no app-level `i2c_set_pin` call (its only callers are inside
`i2c_param_config` and `i2c_master_clear_bus`), and the touch helpers use the IDF driver rather than a
bit-banged path.

**IDF 4.0.1 `i2c_config_t` layout differs from 5.x** (the handoff's protocol doc already notes this):
`+0` mode, `+4` sda_io_num, `+8` sda_pullup_en, `+12` scl_io_num, `+16` scl_pullup_en, `+20` clk_speed.
Both call sites fill exactly this struct.

What 0x400e0850 (called unconditionally at 0x400e1234, before the version test) does: configures port 0, and
if the board byte is 5 it moves SCL to GPIO22 and immediately talks to write address **0xB2 (7-bit 0x59)** —
a v5-variant expander/device init. For version 3 it rewrites the same sda=0/scl=2 config. So on a v3 unit
there is exactly one bus: **SDA GPIO0 / SCL GPIO2 @ 10 kHz — same as the display.**

## 2. The hardware-version gate

Board descriptor: name string at `0x3ffbfd10` ("Rest Plus"), fields at `0x3ffbfe10` (= base + 0x100):

- `0x3ffbfe19` (byte +9) = **major** — statically initialised to 3 in the image
- `0x3ffbfe1a` (byte +10) = 0
- `0x3ffbfe1b` (byte +11) = id (low 7 bits of a byte read from the display)
- `0x3ffbfe1c` (byte +12) = init flag

`hal_update_hardware` @ `0x400e1698` builds the packed argument **3** (`s8i 3,a1,0x10; s8i 0,a1,0x11;
s8i 0,a1,0x12; l32i a10,a1,0x10; call hal_check_restplus_hardware` at 0x400e16b2) and calls
`hal_check_restplus_hardware` @ 0x400e1518. That unpacks a5=3 (low byte), a6=0, a2=0; probes the display at
0x70 (write 0xE0/0x42, read 0xE1, one byte, `& 0x7f`), and on success builds the return as
`(id<<16)|(a6<<8)|3` (it does `movi.n a5,3` right after the read at 0x400e166d). `hal_update_hardware` then
stores byte9 = 3, byte10 = 0, byte11 = id, and logs `Hardware version = %d.%d (middle %d)`.

There are only two writers of desc[9] in the image: 0x400e0696 sets 3 (first-init default when flag==0) and
0x400e16c6 (from hal_check, also 3). **No path sets it to 5 in this image.**

Now the gate in the GPIO task 0x400e11e0:

```
400e1258: l8ui a3, a2, 9
400e125b: bnei a3, 5, . +6
400e125e: call8 . +0x12110        ; -> ts_init @ 400f336c
```

`ts_init` (0x400f336c) is the sole caller's only callee, and it is **only reached when byte9 == 5**.
The whole chain the handoff is based on — `ts_init` → `iqs269_begin(0x44, 33)` @ 0x400f33c3 → the
`vTouchHandlingImprvTask` — is a **version-5 board path**.

## 3. What runs on version 3/4: `Touch_input` + ESP32 capacitive touch pad, channel 7 = GPIO27

app_main @ 0x400d7cc0, around 0x400d7ddc:

```
400d7ddc: l8ui a3, a2, 9
400d7ddf: addi a3, a3, -3
400d7de2: extui a3, a3, 0, 8
400d7de5: bgeui a3, 2, . +0xc      ; skip if NOT (3 or 4)
400d7de8: call8 . +0x7a08          ; -> Touch_input @ 400df7f0
```

`Touch_input` (0x400df7f0) is a one-line xTaskCreate wrapper; the task body is 0x400df63c, task name
"Touch_input" (from `../tasks/Touch_Buttons/Button_handler.c`). It is the only `Touch_input` caller.

Inside 0x400df63c:

- `l8ui a3,a2,9; bnei a3,3,...` at 0x400df64e–651 — a version-3-only threshold block. It stores two 16-bit
  globals via 0x400df538 ("DJB - ext power threshold = %u.") and 0x400df558 ("DJB - bat power threshold = %u.")
  at 0x3ffbfc0e / 0x3ffbfc0c. If desc[0xb] (the id) == 14 → ext 150, bat 75; else ext 100, bat 40.
- 0x400df68b `call 0x40177080` → touch_pad_init (init flag, group-mask 0x3ff, meas time 0x1000/0x7fff, etc.).
- 0x400df691: `a10=3, a11=0, a12=1` → **touch_pad_set_voltage(3,0,1)** = TOUCH_HVOLT_2V7 / TOUCH_LVOLT_0V5 /
  TOUCH_HVOLT_ATTEN_1V (high 2.7 V, low 0.5 V, attenuation 1 V).
- 0x400df69d: `a10=0x14` → **touch_pad_filter_start(20)** = 20 ms IIR filter period.
- Then the loop: `touch_pad_config(7, threshold)`, `touch_pad_read_filtered(7,...)`,
  `touch_pad_read_raw_data(7,...)` — **every call uses channel 7**. Only touch_pad_config call sites in the
  entire image are in this function.
- The threshold at first config: `a11 = 600 (0x258)` then subtracts the 16-bit global at 0x3ffbfc0e
  (ext-power threshold) → **500** (or 450 if id == 14): `touch_pad_config(7, 600 - threshold)`.
- IDF 4.0 touch_pad.h: **TOUCH_PAD_NUM7 = GPIO27** (8=GPIO33, 9=GPIO32, ...).

So a v3/v4 board's top touch input is the ESP32's built-in touch sensor on **GPIO27** (single channel; the
ring is one electrode). GPIO27 is currently unused in `hatch-gen1-bringup.yaml`.

## 4. Proposed test (not yet run)

Working tree has **uncommitted** diagnostic edits in `esphome/hatch-gen1-bringup.yaml` (only these two
additions, +19 lines). Config validated with `esphome config` (valid). **Not compiled/flashed** — the build
cache write is outside the session workspace and the escalation was declined.

```yaml
esp32_touch:
  setup_mode: true
  high_voltage_reference: 2.7V
  low_voltage_reference: 0.5V
  voltage_attenuation: 1V
  iir_filter: 20ms
```

and in `binary_sensor:`:

```yaml
  - platform: esp32_touch
    name: "Touch pad ch7 (GPIO27)"
    id: touch_pad_ch7
    pin: GPIO27
    threshold: 500
```

Test steps:

1. Compile/flash the bring-up yaml as usual (commands in the handoff).
2. Watch `esphome logs`. `setup_mode: true` prints once a second at DEBUG:
   `[D][esp32_touch]: Touch Pad 'Touch pad ch7 (GPIO27)' (Ch7): <value>`.
   ESP32 v1 semantics: absolute smooth counter, **lower = touched**; binary sensor goes ON when value < threshold.
3. Read the baseline with nothing touching the top, then touch the ring. Stock's own threshold is 500
   (450 when the board id is 14); adjust so it sits between baseline and touched values.
4. If the readings look noisy: during the test, comment out the 1 s `iqs269` interval (it does a full bus scan
   and pulses GPIO33 every second) and/or the GPIO33 RDY setup — that whole path is v5-only and is not
   needed for the capacitive pad.
5. On success: replace the placeholder `touch_any` template sensor with this `esp32_touch` binary sensor
   (and decide the user-facing behaviour: the stock task does single-contact / threshold logic).

## 5. Caveats / against the above

- I did not physically test; the version → touch-path mapping is from disassembly. The tie-breaker in favour
  of v3 on this unit: hal_check's low byte is fixed at 3 in this build, and the display works on SCL2 (a v5
  board would get its bus moved to SCL22 and an expander at 0x59).
- The IQS269A itself may simply not be populated on the v3 board; the driver is shared for hw version 5.
- If GPIO27 gives no sensible capacitive readings, do not redo the I²C-bus hunt: port 0 / GPIO0+2 is proven.
  Next places to look would be the exact `Touch_input` threshold logic (id-dependent) or whether GPIO27 was
  damaged / repurposed in this bring-up.
- The other hypotheses from the handoff (wrong I²C address, GPIO22/23 rails, reset, hardware fault) were not
  re-tested here; the version gate supersedes them for this unit.

## Reproduce the key checks

```
cd /Users/rar/hatch
PYTHONSAFEPATH=1 .venv/bin/python tools/q.py work/gen1-listing.txt.xr dump 400f3520
PYTHONSAFEPATH=1 .venv/bin/python tools/q.py work/gen1-listing.txt.xr callers 40171968
PYTHONSAFEPATH=1 .venv/bin/python tools/q.py work/gen1-listing.txt.xr callers 40171398
PYTHONSAFEPATH=1 .venv/bin/python tools/q.py work/gen1-listing.txt.xr dump 400df63c
PYTHONSAFEPATH=1 .venv/bin/python tools/q.py work/gen1-listing.txt.xr dump 400e1698
```
