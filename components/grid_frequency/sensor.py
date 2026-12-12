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
    VARIANT_ESP32C5,
    VARIANT_ESP32C6,
    VARIANT_ESP32C61,
    VARIANT_ESP32H2,
    VARIANT_ESP32P4,
    VARIANT_ESP32S2,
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
    UNIT_SECOND,
    UNIT_PERCENT,
)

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
CONF_GRID_TIME_DEVIATION = "grid_time_deviation"
CONF_ROCOF = "rocof"
UNIT_MHZ_PER_S = "mHz/s"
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
    # Experimental: same driver, compiled but not tested on hardware yet.
    VARIANT_ESP32S2: [1, 2, 3, 4, 5, 6, 7, 8, 9, 10],
    VARIANT_ESP32C5: [1, 2, 3, 4, 5, 6],
    VARIANT_ESP32C6: [0, 1, 2, 3, 4, 5, 6],
    VARIANT_ESP32C61: [1, 3, 4, 5],
    VARIANT_ESP32H2: [1, 2, 3, 4, 5],
    VARIANT_ESP32P4: [16, 17, 18, 19, 20, 21, 22, 23],
}
# Tested on hardware; the others get a warning at compile time.
TESTED_VARIANTS = (VARIANT_ESP32, VARIANT_ESP32C3, VARIANT_ESP32S3)


# RP2040 / RP2350 (experimental): ADC inputs 0-2. GPIO29 is left out, the
# Pico W and Pico 2 W use it for the Wi-Fi chip.
RP2_ADC_PINS = [26, 27, 28]


def _is_rp2():
    is_rp2 = getattr(CORE, "is_rp2", None)  # ESPHome 2026.x+
    return CORE.is_rp2040 if is_rp2 is None else is_rp2


def _validate_pin(value):
    value = cv.Coerce(str)(value).upper()
    number = cv.int_(value[4:] if value.startswith("GPIO") else value)
    if _is_rp2():
        if number not in RP2_ADC_PINS:
            raise cv.Invalid(
                f"GPIO{number} is not an ADC pin on the RP2040/RP2350. "
                "Use one of: GPIO26, GPIO27, GPIO28"
            )
        return number
    if not CORE.is_esp32:
        raise cv.Invalid(
            "grid_frequency needs an ESP32 family chip or an RP2040/RP2350"
        )
    variant = get_esp32_variant()
    if variant not in ADC1_PINS:
        raise cv.Invalid(
            "grid_frequency supports ESP32, ESP32-S2, ESP32-S3, ESP32-C3, "
            f"ESP32-C5, ESP32-C6, ESP32-C61, ESP32-H2 and ESP32-P4, not {variant}"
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
        # how far a grid-driven clock is ahead (+) or behind (-), since start
        cv.Optional(CONF_GRID_TIME_DEVIATION): sensor.sensor_schema(
            unit_of_measurement=UNIT_SECOND,
            accuracy_decimals=3,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:clock-alert-outline",
        ),
        # rate of change of frequency between two consecutive values
        cv.Optional(CONF_ROCOF): sensor.sensor_schema(
            unit_of_measurement=UNIT_MHZ_PER_S,
            accuracy_decimals=2,
            state_class=STATE_CLASS_MEASUREMENT,
            icon="mdi:chart-line-variant",
        ),
        # calibration in use (fixed or learned)
        cv.Optional(CONF_CALIBRATION): sensor.sensor_schema(
            unit_of_measurement=UNIT_PPM,
            accuracy_decimals=2,
            state_class=STATE_CLASS_MEASUREMENT,
            entity_category=ENTITY_CATEGORY_DIAGNOSTIC,
            icon="mdi:tune-vertical",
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


def _warn_experimental(chip):
    _LOGGER.warning(
        "grid_frequency on %s is experimental: it compiles, but has not been "
        "tested on hardware yet. Please report how it works.",
        chip,
    )


async def to_code(config):
    if _is_rp2():
        _warn_experimental("RP2040/RP2350")
    else:
        variant = get_esp32_variant()
        if variant not in TESTED_VARIANTS:
            _warn_experimental(variant)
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
    if conf := config.get(CONF_GRID_TIME_DEVIATION):
        cg.add(var.set_grid_time_deviation_sensor(await sensor.new_sensor(conf)))
    if conf := config.get(CONF_ROCOF):
        cg.add(var.set_rocof_sensor(await sensor.new_sensor(conf)))
