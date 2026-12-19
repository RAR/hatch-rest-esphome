"""Guarded DA213 / MSA311 sampling; read-only discovery unless explicitly enabled."""
from esphome import automation
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import sensor, binary_sensor, i2c
from esphome.const import CONF_ID, CONF_TRIGGER_ID
AUTO_LOAD = ["sensor", "binary_sensor"]
# Declared here rather than imported, so that a build without the expander (the 1st generation Rest+) need not load it.
HatchExpander = cg.esphome_ns.namespace("hatch_expander").class_("HatchExpander", cg.Component)
ns = cg.esphome_ns.namespace("hatch_accelerometer")
HatchAccelerometer = ns.class_("HatchAccelerometer", cg.PollingComponent)
ShakeTrigger = ns.class_("ShakeTrigger", automation.Trigger.template())
CONFIG_SCHEMA = cv.All(cv.Schema({
    cv.GenerateID(): cv.declare_id(HatchAccelerometer),
    # Where the part is: behind the 2nd generation's expander, or on an ESP32 I2C bus (the 1st generation Rest+).
    cv.Exclusive("hatch_expander_id", "bus"): cv.use_id(HatchExpander),
    cv.Exclusive("i2c_id", "bus"): cv.use_id(i2c.I2CBus),
    # Which sign of Z is "upright" where the board sits otherwise than the part's own (see PARTS in da213.h).
    cv.Optional("up_sign"): cv.one_of(1, -1, int=True),
    cv.Optional("allow_initialization", default=False): cv.boolean,
    **{cv.Optional(f"acceleration_{axis}"): sensor.sensor_schema(
        unit_of_measurement="g", accuracy_decimals=3, state_class="measurement",
        icon=f"mdi:axis-{axis}-arrow", entity_category="diagnostic") for axis in ("x", "y", "z")},
    cv.Optional("tilt_angle"): sensor.sensor_schema(
        unit_of_measurement="°", accuracy_decimals=1, state_class="measurement",
        icon="mdi:angle-acute", entity_category="diagnostic"),
    cv.Optional("upright"): binary_sensor.binary_sensor_schema(
        icon="mdi:axis-z-arrow", entity_category="diagnostic"),
    cv.Optional("not_upright"): binary_sensor.binary_sensor_schema(
        icon="mdi:rotate-3d-variant", entity_category="diagnostic"),
    # The Hatch was shaken for about a second. Looked for only while set_shake_enabled(true): see da213.h.
    cv.Optional("on_shake"): automation.validate_automation({cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(ShakeTrigger)}),
}).extend(cv.polling_component_schema("1s")), cv.has_exactly_one_key("hatch_expander_id", "i2c_id"))
async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    if "i2c_id" in config:
        cg.add_define("USE_HATCH_ACCELEROMETER_I2C")
        cg.add(var.set_i2c_bus(await cg.get_variable(config["i2c_id"])))
    else:
        cg.add(var.set_expander(await cg.get_variable(config["hatch_expander_id"])))
    if "up_sign" in config:
        cg.add(var.set_up_sign(config["up_sign"]))
    cg.add(var.set_allow_initialization(config["allow_initialization"]))
    for key in ("acceleration_x", "acceleration_y", "acceleration_z", "tilt_angle"):
        if key in config:
            cg.add(getattr(var, "set_" + key)(await sensor.new_sensor(config[key])))
    for key in ("upright", "not_upright"):
        if key in config:
            cg.add(getattr(var, "set_" + key)(await binary_sensor.new_binary_sensor(config[key])))
    for conf in config.get("on_shake", []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [], conf)
