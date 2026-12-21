"""Experimental RIoT+ diagnostics and opt-in power control; not safety validated."""
import esphome.codegen as cg
import esphome.config_validation as cv
from esphome.components import binary_sensor, sensor, text_sensor, light, media_player, speaker, i2c
from esphome.components.hatch_display import HatchDisplay
from esphome.components.esp32 import include_builtin_idf_component
from esphome import automation
from esphome.components.hatch_expander import HatchExpander
from esphome.const import CONF_ID, CONF_TRIGGER_ID

DEPENDENCIES = ["hatch_expander", "i2c"]
AUTO_LOAD = ["sensor", "binary_sensor", "text_sensor"]
CONF_EXPANDER = "hatch_expander_id"
ns = cg.esphome_ns.namespace("hatch_plus_power")
HatchPlusPower = ns.class_("HatchPlusPower", cg.PollingComponent)
BeforePowerOffTrigger = ns.class_("BeforePowerOffTrigger", automation.Trigger.template())


def validate_control(config):
    if config["allow_nvm_programming"] and not config["allow_control"]:
        raise cv.Invalid("allow_nvm_programming requires allow_control")
    if config["allow_control"]:
        missing = [key for key in ("light_id", "media_player_id", "display_id", "speaker_id", "pwm_channels") if key not in config]
        if missing:
            raise cv.Invalid("allow_control requires " + ", ".join(missing))
    return config


CONFIG_SCHEMA = cv.All(cv.Schema({
    cv.GenerateID(): cv.declare_id(HatchPlusPower),
    cv.Required(CONF_EXPANDER): cv.use_id(HatchExpander),
    cv.Required("i2c_id"): cv.use_id(i2c.I2CBus),
    cv.Optional("allow_control", default=False): cv.boolean,
    cv.Optional("allow_nvm_programming", default=False): cv.boolean,
    cv.Optional("pwm_channels"): cv.All(cv.ensure_list(cv.int_range(min=0, max=15)), cv.Length(min=4, max=4)),
    cv.Optional("light_id"): cv.use_id(light.LightState),
    cv.Optional("media_player_id"): cv.use_id(media_player.MediaPlayer),
    cv.Optional("display_id"): cv.use_id(HatchDisplay),
    cv.Optional("speaker_id"): cv.use_id(speaker.Speaker),
    cv.Optional("battery_percent"): sensor.sensor_schema(
        unit_of_measurement="%", accuracy_decimals=0, device_class="battery",
        state_class="measurement", icon="mdi:battery", entity_category="diagnostic"),
    cv.Optional("battery_report_age"): sensor.sensor_schema(
        unit_of_measurement="s", accuracy_decimals=1, device_class="duration",
        state_class="measurement", icon="mdi:timer-outline", entity_category="diagnostic"),
    cv.Optional("battery_report_accepted"): binary_sensor.binary_sensor_schema(
        icon="mdi:check-circle-outline", entity_category="diagnostic"),
    cv.Optional("owner_fault"): binary_sensor.binary_sensor_schema(
        device_class="problem", icon="mdi:alert-circle-outline", entity_category="diagnostic"),
    cv.Optional("power_status"): sensor.sensor_schema(
        accuracy_decimals=0, icon="mdi:list-status", entity_category="diagnostic"),
    cv.Optional("status_74"): sensor.sensor_schema(
        accuracy_decimals=0, icon="mdi:chip", entity_category="diagnostic"),
    cv.Optional("status_75"): sensor.sensor_schema(
        accuracy_decimals=0, icon="mdi:chip", entity_category="diagnostic"),
    cv.Optional("status_76"): sensor.sensor_schema(
        accuracy_decimals=0, icon="mdi:chip", entity_category="diagnostic"),
    cv.Optional("external_power_present"): binary_sensor.binary_sensor_schema(
        device_class="power", icon="mdi:power-plug", entity_category="diagnostic"),
    cv.Optional("wireless_voltage_present"): binary_sensor.binary_sensor_schema(
        device_class="power", icon="mdi:battery-charging-wireless", entity_category="diagnostic"),
    cv.Optional("charge_enable_logic"): binary_sensor.binary_sensor_schema(
        icon="mdi:toggle-switch-outline", entity_category="diagnostic"),
    # What the charging logic sees and decides (control mode only). They observe; none of them changes what is switched.
    cv.Optional("charge_state"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="measurement", icon="mdi:state-machine", entity_category="diagnostic"),
    cv.Optional("charge_temperature"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="measurement", icon="mdi:thermometer", entity_category="diagnostic"),
    cv.Optional("power_source_flags"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="measurement", icon="mdi:power-plug-outline", entity_category="diagnostic"),
    cv.Optional("battery_comparator_index"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="measurement", icon="mdi:stairs", entity_category="diagnostic"),
    cv.Optional("battery_voltage"): sensor.sensor_schema(
        unit_of_measurement="mV", device_class="voltage", accuracy_decimals=0, state_class="measurement", icon="mdi:sine-wave", entity_category="diagnostic"),
    cv.Optional("charge_register"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="measurement", icon="mdi:chip", entity_category="diagnostic"),
    cv.Optional("charge_state_changes"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="total_increasing", icon="mdi:counter", entity_category="diagnostic"),
    cv.Optional("battery_reports_rejected"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="total_increasing", icon="mdi:counter", entity_category="diagnostic"),
    cv.Optional("power_chip_resets"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="total_increasing", icon="mdi:counter", entity_category="diagnostic"),
    cv.Optional("charge_write_failures"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="total_increasing", icon="mdi:counter", entity_category="diagnostic"),
    cv.Optional("charge_thermal_latch"): binary_sensor.binary_sensor_schema(
        icon="mdi:thermometer-alert", entity_category="diagnostic"),
    # The charger chip's own "charging" line (status bit 0x3A8 reading 0), which every raised charge level waits for.
    cv.Optional("charger_charging"): binary_sensor.binary_sensor_schema(
        device_class="battery_charging", icon="mdi:battery-charging", entity_category="diagnostic"),
    # The board's hardware version (8.0.2 ...), read once after the start as the original reads it, and the voltage
    # it was read from. Asking for either switches the board's ID line on for a moment at each start; nothing in the
    # firmware acts on the result.
    # Problems that used to leave no trace (health.h). They report; none of them changes what is switched.
    cv.Optional("amplifier_problem"): binary_sensor.binary_sensor_schema(
        device_class="problem", icon="mdi:volume-off", entity_category="diagnostic"),
    cv.Optional("amplifier_enable_failures"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="total_increasing", icon="mdi:counter", entity_category="diagnostic"),
    cv.Optional("charge_temperature_read_failures"): sensor.sensor_schema(
        accuracy_decimals=0, state_class="total_increasing", icon="mdi:counter", entity_category="diagnostic"),
    cv.Optional("fault_causes"): text_sensor.text_sensor_schema(
        icon="mdi:alert-circle-outline", entity_category="diagnostic"),
    cv.Optional("power_latch"): binary_sensor.binary_sensor_schema(
        icon="mdi:battery-lock", entity_category="diagnostic"),
    # Run right before the write that switches the unit off, each time it is tried.
    cv.Optional("on_before_power_off"): automation.validate_automation(
        {cv.GenerateID(CONF_TRIGGER_ID): cv.declare_id(BeforePowerOffTrigger)}),
    cv.Optional("hardware_version"): text_sensor.text_sensor_schema(
        icon="mdi:chip", entity_category="diagnostic"),
    cv.Optional("hardware_id_voltage"): sensor.sensor_schema(
        unit_of_measurement="mV", device_class="voltage", accuracy_decimals=0, state_class="measurement",
        icon="mdi:sine-wave", entity_category="diagnostic"),
}).extend(cv.polling_component_schema("30s")), validate_control)


def validate_idf(config):
    """The battery is read through ESP-IDF 5's legacy ADC calibration (esp_adc_cal, adc_idf_adapter.h), which
    reproduces the stock firmware's voltages and which ESP-IDF 6 removed. Until a port is checked on a 2nd
    generation Hatch, its builds stay on ESP-IDF 5."""
    try:
        from esphome.components.esp32 import idf_version
        version = idf_version()
    except (ImportError, KeyError):  # ESPHome before idf_version() (ESP-IDF 5 only), or not an ESP32 build
        return config
    if version >= cv.Version(6, 0, 0):
        raise cv.Invalid(
            f"hatch_plus_power needs ESP-IDF 5 (its battery reading uses the legacy ADC calibration that ESP-IDF 6 "
            f"removed), got {version}. Set esp32: framework: version: 5.5.6, as hatch-plus-example.yaml does."
        )
    return config


FINAL_VALIDATE_SCHEMA = validate_idf


async def to_code(config):
    include_builtin_idf_component("driver")
    include_builtin_idf_component("esp_adc")
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_expander(await cg.get_variable(config[CONF_EXPANDER])))
    cg.add(var.set_i2c_bus(await cg.get_variable(config["i2c_id"])))
    cg.add(var.set_allow_control(config["allow_control"]))
    cg.add(var.set_allow_nvm_programming(config["allow_nvm_programming"]))
    if "pwm_channels" in config:
        cg.add(var.set_pwm_channels(config["pwm_channels"]))
    for key, setter in (("light_id", "set_light"), ("media_player_id", "set_player"), ("display_id", "set_display"), ("speaker_id", "set_speaker")):
        if key in config:
            cg.add(getattr(var, setter)(await cg.get_variable(config[key])))
    for key in ("battery_percent", "battery_report_age", "power_status", "status_74", "status_75", "status_76",
                "charge_state", "charge_temperature", "power_source_flags", "battery_comparator_index", "battery_voltage",
                "charge_register", "charge_state_changes", "battery_reports_rejected", "power_chip_resets", "charge_write_failures",
                "hardware_id_voltage", "amplifier_enable_failures", "charge_temperature_read_failures"):
        if key in config:
            cg.add(getattr(var, f"set_{key}")(await sensor.new_sensor(config[key])))
    for key in ("external_power_present", "wireless_voltage_present", "charge_enable_logic", "battery_report_accepted", "owner_fault",
                "charge_thermal_latch", "charger_charging", "amplifier_problem", "power_latch"):
        if key in config:
            cg.add(getattr(var, f"set_{key}")(await binary_sensor.new_binary_sensor(config[key])))
    if "hardware_version" in config:
        cg.add(var.set_hardware_version(await text_sensor.new_text_sensor(config["hardware_version"])))
    if "fault_causes" in config:
        cg.add(var.set_fault_causes(await text_sensor.new_text_sensor(config["fault_causes"])))
    for conf in config.get("on_before_power_off", []):
        trigger = cg.new_Pvariable(conf[CONF_TRIGGER_ID], var)
        await automation.build_automation(trigger, [], conf)
