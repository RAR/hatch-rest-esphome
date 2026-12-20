"""The 1st generation Rest+'s battery and power line (power_math.h): the battery's voltage and percent, external power,
Volume - (on the same line as the power), and turning off at a critical battery, as the original firmware does."""
import esphome.codegen as cg
from esphome.components import binary_sensor, esp32, sensor
import esphome.config_validation as cv
from esphome.const import (
    CONF_ID,
    DEVICE_CLASS_BATTERY,
    DEVICE_CLASS_BATTERY_CHARGING,
    DEVICE_CLASS_PLUG,
    DEVICE_CLASS_VOLTAGE,
    ENTITY_CATEGORY_DIAGNOSTIC,
    PLATFORM_ESP32,
    STATE_CLASS_MEASUREMENT,
    UNIT_PERCENT,
    UNIT_VOLT,
)

CODEOWNERS = []
DEPENDENCIES = ["esp32"]
AUTO_LOAD = ["sensor", "binary_sensor"]

CONF_BATTERY_LEVEL = "battery_level"
CONF_BATTERY_VOLTAGE = "battery_voltage"
CONF_POWER_SENSE_VOLTAGE = "power_sense_voltage"
CONF_EXTERNAL_POWER = "external_power"
CONF_CHARGING = "charging"
CONF_VOLUME_DOWN = "volume_down"
CONF_CRITICAL_VOLTAGE = "critical_voltage"
CONF_WAKE_INTERVAL = "wake_interval"

hatch_gen1_power_ns = cg.esphome_ns.namespace("hatch_gen1_power")
HatchGen1Power = hatch_gen1_power_ns.class_("HatchGen1Power", cg.Component)

CONFIG_SCHEMA = cv.All(
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(HatchGen1Power),
            cv.Optional(CONF_BATTERY_LEVEL): sensor.sensor_schema(
                unit_of_measurement=UNIT_PERCENT,
                accuracy_decimals=0,
                device_class=DEVICE_CLASS_BATTERY,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            cv.Optional(CONF_BATTERY_VOLTAGE): sensor.sensor_schema(
                unit_of_measurement=UNIT_VOLT,
                accuracy_decimals=2,
                device_class=DEVICE_CLASS_VOLTAGE,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_POWER_SENSE_VOLTAGE): sensor.sensor_schema(
                unit_of_measurement=UNIT_VOLT,
                accuracy_decimals=2,
                device_class=DEVICE_CLASS_VOLTAGE,
                state_class=STATE_CLASS_MEASUREMENT,
                entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            ),
            cv.Optional(CONF_EXTERNAL_POWER): binary_sensor.binary_sensor_schema(device_class=DEVICE_CLASS_PLUG),
            cv.Optional(CONF_CHARGING): binary_sensor.binary_sensor_schema(
                device_class=DEVICE_CLASS_BATTERY_CHARGING
            ),
            cv.Optional(CONF_VOLUME_DOWN): binary_sensor.binary_sensor_schema(),
            # The original's: 3.0 V, averaged over half a minute.
            cv.Optional(CONF_CRITICAL_VOLTAGE, default="3.0V"): cv.All(cv.voltage, cv.Range(min=2.8, max=3.5)),
            # A wake now and then while off, in case the line never brings it back.
            cv.Optional(CONF_WAKE_INTERVAL, default="1h"): cv.All(
                cv.positive_time_period_seconds, cv.Range(min=cv.TimePeriod(seconds=60))
            ),
        }
    ).extend(cv.COMPONENT_SCHEMA),
    cv.only_on([PLATFORM_ESP32]),
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)

    # The sleep program runs on the coprocessor (ULP FSM), which ESPHome leaves out of the build.
    esp32.include_builtin_idf_component("ulp")
    esp32.add_idf_sdkconfig_option("CONFIG_ULP_COPROC_ENABLED", True)
    esp32.add_idf_sdkconfig_option("CONFIG_ULP_COPROC_TYPE_FSM", True)
    esp32.add_idf_sdkconfig_option("CONFIG_ULP_COPROC_RESERVE_MEM", 512)

    cg.add(var.set_critical_mv(int(round(config[CONF_CRITICAL_VOLTAGE] * 1000))))
    cg.add(var.set_wake_interval_s(config[CONF_WAKE_INTERVAL].total_seconds))
    for key, setter in (
        (CONF_BATTERY_LEVEL, var.set_battery_level_sensor),
        (CONF_BATTERY_VOLTAGE, var.set_battery_voltage_sensor),
        (CONF_POWER_SENSE_VOLTAGE, var.set_power_sense_voltage_sensor),
    ):
        if key in config:
            cg.add(setter(await sensor.new_sensor(config[key])))
    for key, setter in (
        (CONF_EXTERNAL_POWER, var.set_external_power_binary_sensor),
        (CONF_CHARGING, var.set_charging_binary_sensor),
        (CONF_VOLUME_DOWN, var.set_volume_down_binary_sensor),
    ):
        if key in config:
            cg.add(setter(await binary_sensor.new_binary_sensor(config[key])))
