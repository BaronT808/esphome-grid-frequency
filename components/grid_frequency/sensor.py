"""ESPHome sensor platform: measure the mains frequency with the ADC.

Copyright (C) 2026 BaronT808 – GPL-3.0
"""

import logging

import esphome.codegen as cg
from esphome.components import sensor
from esphome.components import time as time_
from esphome.components.esp32 import (
    VARIANT_ESP32,
    VARIANT_ESP32C3,
    VARIANT_ESP32S3,
    add_idf_sdkconfig_option,
    get_esp32_variant,
)
import esphome.config_validation as cv
import esphome.final_validate as fv
from esphome.core import CORE

try:  # ESPHome 2025.10+ leaves unused ESP-IDF components out of the build
    from esphome.components.esp32 import include_builtin_idf_component
except ImportError:  # older ESPHome builds everything
    include_builtin_idf_component = None
from esphome.const import (
    CONF_FREQUENCY,
    CONF_ID,
    CONF_PIN,
    CONF_PLATFORM,
    CONF_TIME_ID,
    DEVICE_CLASS_FREQUENCY,
    ENTITY_CATEGORY_DIAGNOSTIC,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_HERTZ,
    UNIT_PERCENT,
)

DEPENDENCIES = ["esp32"]
CODEOWNERS = ["@BaronT808"]

_LOGGER = logging.getLogger(__name__)

CONF_SIGNAL_LEVEL = "signal_level"
CONF_QUALITY = "quality"
CONF_CALIBRATION_PPM = "calibration_ppm"
CONF_NOMINAL_FREQUENCY = "nominal_frequency"
CONF_SAMPLE_RATE = "sample_rate"
CONF_MIN_SIGNAL_LEVEL = "min_signal_level"
CONF_MIN_QUALITY = "min_quality"
CONF_MAX_JUMP = "max_jump"
CONF_ADC_RESTARTS = "adc_restarts"
CONF_BUFFER_OVERFLOWS = "buffer_overflows"
CONF_REJECTED_OUTLIERS = "rejected_outliers"
CONF_MEASURED_SAMPLE_RATE = "measured_sample_rate"
CONF_CALIBRATION = "calibration"
CONF_RIPPLE_CONTROL = "ripple_control"
CONF_RIPPLE_FREQUENCY = "ripple_frequency"
CONF_RIPPLE_SCAN_FREQUENCY = "ripple_scan_frequency"
CONF_RIPPLE_SCAN_LEVEL = "ripple_scan_level"
CONF_RIPPLE_SCAN_RATIO = "ripple_scan_ratio"
CALIBRATION_AUTO = "auto"
UNIT_PPM = "ppm"

grid_frequency_ns = cg.esphome_ns.namespace("grid_frequency")
GridFrequencyComponent = grid_frequency_ns.class_(
    "GridFrequencyComponent", cg.PollingComponent
)

# Only ADC1 works together with Wi-Fi.
ADC1_PINS = {
    VARIANT_ESP32: [32, 33, 34, 35, 36, 37, 38, 39],
    VARIANT_ESP32C3: [0, 1, 2, 3, 4],
    VARIANT_ESP32S3: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10],
}


def _validate_pin(value):
    value = cv.Coerce(str)(value).upper()
    number = cv.int_(value[4:] if value.startswith("GPIO") else value)
    variant = get_esp32_variant()
    if variant not in ADC1_PINS:
        raise cv.Invalid(
            f"grid_frequency supports ESP32, ESP32-C3 and ESP32-S3, not {variant}"
        )
    if number not in ADC1_PINS[variant]:
        allowed = ", ".join(f"GPIO{p}" for p in ADC1_PINS[variant])
        raise cv.Invalid(
            f"GPIO{number} is not an ADC1 pin on {variant}. Use one of: {allowed}"
        )
    return number


CONFIG_SCHEMA = cv.Schema(
    {
        cv.GenerateID(): cv.declare_id(GridFrequencyComponent),
        cv.Required(CONF_PIN): _validate_pin,
        cv.Optional(CONF_NOMINAL_FREQUENCY, default=50): cv.one_of(50, 60, int=True),
        # a fixed value, or "auto": learn it from network time (SNTP).
        # Left out: auto if an sntp time source is configured, else 0.
        cv.Optional(CONF_CALIBRATION_PPM): cv.Any(
            cv.one_of(CALIBRATION_AUTO, lower=True),
            cv.float_range(min=-200.0, max=200.0),
        ),
        cv.OnlyWith(CONF_TIME_ID, "time"): cv.use_id(time_.RealTimeClock),
        cv.Optional(CONF_SAMPLE_RATE, default=20000): cv.int_range(
            min=20000, max=40000
        ),
        cv.Optional(CONF_MIN_SIGNAL_LEVEL, default=1.0): cv.float_range(
            min=0.0, max=100.0
        ),
        cv.Optional(CONF_MIN_QUALITY, default=30.0): cv.float_range(
            min=0.0, max=100.0
        ),
        # Hz; 0 turns the jump filter off
        cv.Optional(CONF_MAX_JUMP, default=0.05): cv.float_range(min=0.0, max=5.0),
        # ripple control tone (Tonfrequenz-Rundsteuerung), experimental
        cv.Optional(CONF_RIPPLE_FREQUENCY, default=216.6667): cv.float_range(
            min=100.0, max=1500.0
        ),
        cv.Optional(CONF_FREQUENCY): sensor.sensor_schema(
            unit_of_measurement=UNIT_HERTZ,
            accuracy_decimals=4,
            device_class=DEVICE_CLASS_FREQUENCY,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:sine-wave",
        ),
        cv.Optional(CONF_SIGNAL_LEVEL): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=1,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:signal",
        ),
        cv.Optional(CONF_QUALITY): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=0,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:check-decagram-outline",
        ),
        # Counters since boot, for diagnosis (watchdog, overflows, jump filter)
        cv.Optional(CONF_ADC_RESTARTS): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:restart",
        ),
        cv.Optional(CONF_BUFFER_OVERFLOWS): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:tray-full",
        ),
        cv.Optional(CONF_REJECTED_OUTLIERS): sensor.sensor_schema(
            accuracy_decimals=0,
            state_class=STATE_CLASS_TOTAL_INCREASING,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:filter-remove-outline",
        ),
        # calibration in use (fixed or learned)
        cv.Optional(CONF_CALIBRATION): sensor.sensor_schema(
            unit_of_measurement=UNIT_PPM,
            accuracy_decimals=2,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:tune-vertical",
        ),
        # level of the ripple control tone in % of the mains hum, experimental
        cv.Optional(CONF_RIPPLE_CONTROL): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=3,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:sine-wave",
        ),
        # search all known ripple control frequencies, experimental:
        # the frequency that stands out and its level
        cv.Optional(CONF_RIPPLE_SCAN_FREQUENCY): sensor.sensor_schema(
            unit_of_measurement=UNIT_HERTZ,
            accuracy_decimals=2,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:radar",
        ),
        cv.Optional(CONF_RIPPLE_SCAN_LEVEL): sensor.sensor_schema(
            unit_of_measurement=UNIT_PERCENT,
            accuracy_decimals=3,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:radar",
        ),
        # how far the strongest frequency lies above its own background
        cv.Optional(CONF_RIPPLE_SCAN_RATIO): sensor.sensor_schema(
            accuracy_decimals=2,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:radar",
        ),
        # ADC sample rate measured against the ESP timer (crystal)
        cv.Optional(CONF_MEASURED_SAMPLE_RATE): sensor.sensor_schema(
            unit_of_measurement=UNIT_HERTZ,
            accuracy_decimals=3,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:metronome",
        ),
    }
).extend(cv.polling_component_schema("3s"))


def _sntp_clock(config, full_config):
    """True if the time source in time_id is an sntp clock."""
    if CONF_TIME_ID not in config:
        return False
    for clock in full_config.get("time", []):
        if clock.get(CONF_ID) == config[CONF_TIME_ID]:
            return clock.get(CONF_PLATFORM) == "sntp"
    return False


def _final_validate(config):
    if config.get(CONF_CALIBRATION_PPM) != CALIBRATION_AUTO:
        return config
    if CONF_TIME_ID not in config:
        raise cv.Invalid(
            "calibration_ppm: auto learns the crystal error from network time. "
            "Add a time source:\n  time:\n    - platform: sntp"
        )
    for clock in fv.full_config.get().get("time", []):
        if clock.get(CONF_ID) == config[CONF_TIME_ID] and clock.get(CONF_PLATFORM) != "sntp":
            raise cv.Invalid(
                f"calibration_ppm: auto needs 'time: - platform: sntp'. "
                f"'{clock.get(CONF_PLATFORM)}' only corrects whole seconds, which is too coarse."
            )
    return config


FINAL_VALIDATE_SCHEMA = _final_validate


async def to_code(config):
    if include_builtin_idf_component is not None:
        # the continuous ADC driver lives in ESP-IDF's esp_adc component
        include_builtin_idf_component("esp_adc")
    # Keep the ADC interrupt running while the flash is written (NVS,
    # preferences). Without it the ESP32-S3 can stop delivering samples.
    add_idf_sdkconfig_option("CONFIG_ADC_CONTINUOUS_ISR_IRAM_SAFE", True)
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    cg.add(var.set_gpio(config[CONF_PIN]))
    cg.add(var.set_nominal_frequency(config[CONF_NOMINAL_FREQUENCY]))
    calibration = config.get(CONF_CALIBRATION_PPM)
    if calibration is None:
        # default: learn it whenever network time is there
        calibration = CALIBRATION_AUTO if _sntp_clock(config, CORE.config) else 0.0
        if calibration == 0.0:
            _LOGGER.info(
                "grid_frequency: no 'time: - platform: sntp', so calibration_ppm is 0. "
                "Add sntp to let the ESP learn its crystal error (calibration_ppm: auto)."
            )
    if calibration == CALIBRATION_AUTO:
        cg.add_define("USE_GRID_FREQUENCY_AUTO_CALIBRATION")
        clock = await cg.get_variable(config[CONF_TIME_ID])
        cg.add(var.set_auto_calibration(clock))
    else:
        cg.add(var.set_calibration_ppm(calibration))
    cg.add(var.set_sample_rate(config[CONF_SAMPLE_RATE]))
    cg.add(var.set_min_signal_level(config[CONF_MIN_SIGNAL_LEVEL]))
    cg.add(var.set_min_quality(config[CONF_MIN_QUALITY]))
    cg.add(var.set_max_jump(config[CONF_MAX_JUMP]))
    if conf := config.get(CONF_FREQUENCY):
        cg.add(var.set_frequency_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_SIGNAL_LEVEL):
        cg.add(var.set_signal_level_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_QUALITY):
        cg.add(var.set_quality_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_ADC_RESTARTS):
        cg.add(var.set_adc_restarts_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_BUFFER_OVERFLOWS):
        cg.add(var.set_buffer_overflows_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_REJECTED_OUTLIERS):
        cg.add(var.set_rejected_outliers_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_MEASURED_SAMPLE_RATE):
        cg.add(var.set_measured_sample_rate_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_CALIBRATION):
        cg.add(var.set_calibration_sensor(await sensor.new_sensor(conf)))
    cg.add(var.set_ripple_frequency(config[CONF_RIPPLE_FREQUENCY]))
    if conf := config.get(CONF_RIPPLE_CONTROL):
        cg.add(var.set_ripple_control_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_RIPPLE_SCAN_FREQUENCY):
        cg.add(var.set_ripple_scan_frequency_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_RIPPLE_SCAN_LEVEL):
        cg.add(var.set_ripple_scan_level_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_RIPPLE_SCAN_RATIO):
        cg.add(var.set_ripple_scan_ratio_sensor(await sensor.new_sensor(conf)))
