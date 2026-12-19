import esphome.codegen as cg
from esphome.components import media_source
import esphome.config_validation as cv
from esphome.const import CONF_ID

AUTO_LOAD = ["audio"]

hatch_noise_ns = cg.esphome_ns.namespace("hatch_noise")
HatchNoiseSource = hatch_noise_ns.class_("HatchNoiseSource", cg.Component, media_source.MediaSource)

CONFIG_SCHEMA = cv.All(
    media_source.media_source_schema(HatchNoiseSource).extend(cv.COMPONENT_SCHEMA),
    cv.only_on_esp32,
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await media_source.register_media_source(var, config)
