"""Discrete Plus indicator lights using the existing, safety-gated power owner."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, light
from esphome.components.light.types import LightEffect
import esphome.final_validate as fv
from esphome.components.hatch_plus_power import HatchPlusPower
from esphome.components.hatch_plus import HatchPlus
from esphome.const import CONF_ID, CONF_OUTPUT_ID, CONF_INITIAL_STATE, CONF_EFFECT

DEPENDENCIES = ["hatch_plus_power", "wifi"]
ns = cg.esphome_ns.namespace("hatch_plus_indicator")
HatchPlusIndicator = ns.class_("HatchPlusIndicator", light.LightOutput, cg.Component)
AutomaticEffect = ns.class_("AutomaticEffect", LightEffect)
CONF_POWER = "hatch_plus_power_id"
CONF_HATCH = "hatch_plus_id"
CONF_INDICATOR = "indicator"
CONF_UPRIGHT = "upright_id"
CONF_CONNECTED = "connected_id"
CONF_AWAY = "away_id"
CONF_AUTOMATIC_ID = "automatic_effect_id"


CONF_START_EFFECT = "start_effect"


def _esphome_at_least(major, minor):
    from esphome.const import __version__
    parts = [int(p) for p in __version__.split(".")[:2] if p.isdigit()]
    return len(parts) == 2 and tuple(parts) >= (major, minor)


def move_initial_effect(config):
    """`initial_state: effect:` (as written before) becomes `start_effect:`, before the light schema sees it."""
    if isinstance(config, dict) and isinstance(config.get(CONF_INITIAL_STATE), dict) \
            and CONF_EFFECT in config[CONF_INITIAL_STATE]:
        config = dict(config)
        initial = dict(config[CONF_INITIAL_STATE])
        config.setdefault(CONF_START_EFFECT, initial.pop(CONF_EFFECT))
        config[CONF_INITIAL_STATE] = initial
    return config


def validate_config(config):
    if config[CONF_INDICATOR] == "lock" and CONF_HATCH not in config:
        raise cv.Invalid("lock indicator requires hatch_plus_id")
    if config.get("effects") and _esphome_at_least(2026, 11):
        raise cv.Invalid("effects: from ESPHome 2026.11 an indicator has only its built-in Automatic effect")
    for effect in config.get("effects", []):
        for value in effect.values():
            if isinstance(value, dict) and value.get("name", "").lower() == "automatic":
                raise cv.Invalid("Automatic is a built-in indicator effect; choose another effect name")
    return config


CONFIG_SCHEMA = cv.All(
    move_initial_effect,
    light.light_schema(HatchPlusIndicator, light.LightType.RGB, default_restore_mode="ALWAYS_ON")
    .extend({
        cv.Optional("entity_category", default="config"): cv.entity_category,
        cv.Optional(light.CONF_RESUME_EFFECT, default=True): cv.boolean,
        cv.Required(CONF_POWER): cv.use_id(HatchPlusPower),
        cv.Required(CONF_INDICATOR): cv.enum({"wifi": 0, "battery": 1, "lock": 2}, lower=True),
        cv.Optional(CONF_HATCH): cv.use_id(HatchPlus),
        # "The Hatch stands upright" (the accelerometer's sensor): the automatic status is then dark while it does,
        # as on the original firmware. The indicators are on the underside.
        cv.Optional(CONF_UPRIGHT): cv.use_id(binary_sensor.BinarySensor),
        # For the Wi-Fi indicator: "connected to Home Assistant" (a `status` binary sensor). Yellow then means Wi-Fi
        # without Home Assistant, as the original shows yellow for Wi-Fi without its cloud.
        cv.Optional(CONF_CONNECTED): cv.use_id(binary_sensor.BinarySensor),
        # For the Wi-Fi indicator: "the Wi-Fi is off on purpose" (travel mode): yellow while it is on.
        cv.Optional(CONF_AWAY): cv.use_id(binary_sensor.BinarySensor),
        cv.GenerateID(CONF_AUTOMATIC_ID): cv.declare_id(AutomaticEffect),
        # What the indicator starts with: "Automatic" (its built-in status) or "None". Kept outside
        # initial_state: ESPHome's light checks look for an initial effect among the light's own effects.
        cv.Optional(CONF_START_EFFECT, default="Automatic"): cv.one_of("Automatic", "None", lower=False),
        cv.Optional("default_transition_length", default="0s"): cv.positive_time_period_milliseconds,
        cv.Optional("gamma_correct", default=1.0): cv.positive_float,
    }).extend(cv.COMPONENT_SCHEMA),
    validate_config,
)


def final_validate(config):
    matches = [entry for entry in fv.full_config.get().get("light", [])
               if entry.get("platform") == "hatch_plus_indicator"
               and entry[CONF_POWER] == config[CONF_POWER]
               and entry[CONF_INDICATOR] == config[CONF_INDICATOR]]
    if len(matches) > 1:
        raise cv.Invalid("Each indicator may have only one light per power owner")
    return config


FINAL_VALIDATE_SCHEMA = final_validate


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_OUTPUT_ID])
    await cg.register_component(var, config)
    cg.add(var.set_power(await cg.get_variable(config[CONF_POWER])))
    cg.add(var.set_indicator(config[CONF_INDICATOR]))
    if CONF_HATCH in config:
        cg.add(var.set_hatch_plus(await cg.get_variable(config[CONF_HATCH])))
    if CONF_UPRIGHT in config:
        cg.add(var.set_upright(await cg.get_variable(config[CONF_UPRIGHT])))
    if CONF_CONNECTED in config:
        cg.add(var.set_connected(await cg.get_variable(config[CONF_CONNECTED])))
    if CONF_AWAY in config:
        cg.add(var.set_away(await cg.get_variable(config[CONF_AWAY])))

    automatic = config[CONF_START_EFFECT] == "Automatic"
    light_config = {k: v for k, v in config.items() if k != CONF_START_EFFECT}
    await light.register_light(var, light_config)
    state = await cg.get_variable(config[CONF_ID])
    effect = cg.new_Pvariable(config[CONF_AUTOMATIC_ID], var)
    # From 2026.12 a light's effects are compiled in only where a light has some in its YAML: this one adds its own.
    cg.add_define("USE_LIGHT_EFFECTS")
    cg.add(var.attach_automatic(state, effect))
    cg.add(var.set_start_automatic(automatic))
