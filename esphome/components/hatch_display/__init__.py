"""hatch_display: the Hatch's 4-digit clock.

Two kinds of clock, chosen with `bus:`:

  bus: uart (the default; 2nd generation Rest+ and Rest). The display has its own MCU; the ESP32 only sends frames
  (19200 8O1, TX GPIO27). See docs/display-protocol.md:
    08 S0 S1 S2 S3 M   digits (stock font) + misc (bit 0 = centre colon)
    18 B               brightness, from a 16-entry table: level 0 = brightest, 15 = off
  The display stays dark until it receives a brightness frame, so one is sent at setup.

  bus: vk16k33 (1st generation Rest+, HBRESTPLUS). A VK16K33 (HT16K33-compatible) LED driver at I2C 0x70 drives the
  digits directly, and also the four lights underneath and the key scan of three buttons (see hatch_display.h).
  See docs/rest-plus-gen1-protocol.md.
"""
import esphome.codegen as cg
from esphome.components import i2c, uart
import esphome.config_validation as cv
from esphome.const import CONF_BRIGHTNESS, CONF_ID, CONF_UART_ID

CONF_BUS = "bus"

hatch_display_ns = cg.esphome_ns.namespace("hatch_display")
HatchDisplay = hatch_display_ns.class_("HatchDisplay", cg.Component)

_BASE = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(HatchDisplay),
        # 0 = brightest, 15 = off (the display's own scale).
        cv.Optional(CONF_BRIGHTNESS, default=4): cv.int_range(min=0, max=15),
    }
).extend(cv.COMPONENT_SCHEMA)

CONFIG_SCHEMA = cv.typed_schema(
    {
        "uart": _BASE.extend(uart.UART_DEVICE_SCHEMA),
        "vk16k33": _BASE.extend(i2c.i2c_device_schema(0x70)),
    },
    key=CONF_BUS,
    default_type="uart",
    lower=True,
)

_FINAL_VALIDATE_UART = uart.final_validate_device_schema(
    "hatch_display", baud_rate=19200, data_bits=8, parity="ODD", stop_bits=1, require_tx=True
)


def _final_validate(config):
    if config[CONF_BUS] == "uart":
        return _FINAL_VALIDATE_UART(config)
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    if config[CONF_BUS] == "vk16k33":
        cg.add_define("USE_HATCH_DISPLAY_VK16K33")
        await i2c.register_i2c_device(var, config)
    else:
        await uart.register_uart_device(var, config)
    cg.add(var.set_initial_brightness(config[CONF_BRIGHTNESS]))
