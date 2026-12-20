import esphome.codegen as cg
from esphome.components import media_source
import esphome.config_validation as cv
from esphome.const import CONF_CLK_PIN, CONF_CS_PIN, CONF_FREQUENCY, CONF_ID, CONF_MISO_PIN, CONF_MOSI_PIN
from esphome import pins

AUTO_LOAD = ["audio", "network"]

CONF_DUMP_PORT = "dump_port"

hatch_stock_sounds_ns = cg.esphome_ns.namespace("hatch_stock_sounds")
HatchStockSounds = hatch_stock_sounds_ns.class_("HatchStockSounds", cg.Component, media_source.MediaSource)

# The original's wiring on the 1st generation board (its ExtFlash config: HSPI, 10 MHz).
CONFIG_SCHEMA = cv.All(
    media_source.media_source_schema(HatchStockSounds)
    .extend(
        {
            cv.Optional(CONF_CLK_PIN, default=14): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_MOSI_PIN, default=13): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_MISO_PIN, default=34): pins.internal_gpio_input_pin_number,
            cv.Optional(CONF_CS_PIN, default=15): pins.internal_gpio_output_pin_number,
            cv.Optional(CONF_FREQUENCY, default="10MHz"): cv.All(cv.frequency, cv.Range(min=1e6, max=20e6)),
            # For a backup of the chip: a read-only copy over TCP. Leave it out but to make one.
            cv.Optional(CONF_DUMP_PORT): cv.port,
        }
    )
    .extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await media_source.register_media_source(var, config)
    cg.add(var.set_pins(config[CONF_CLK_PIN], config[CONF_MOSI_PIN], config[CONF_MISO_PIN], config[CONF_CS_PIN]))
    cg.add(var.set_frequency(int(config[CONF_FREQUENCY])))
    if CONF_DUMP_PORT in config:
        cg.add(var.set_dump_port(config[CONF_DUMP_PORT]))
