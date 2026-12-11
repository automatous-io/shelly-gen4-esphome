import esphome.codegen as cg
from esphome.components import binary_sensor, sensor, uart
import esphome.config_validation as cv
from esphome.const import (
    CONF_ADDRESS,
    CONF_CURRENT,
    CONF_ENERGY,
    CONF_FREQUENCY,
    CONF_ID,
    CONF_LINE_FREQUENCY,
    CONF_POWER,
    CONF_RESET,
    CONF_VOLTAGE,
    DEVICE_CLASS_CURRENT,
    DEVICE_CLASS_ENERGY,
    DEVICE_CLASS_FREQUENCY,
    DEVICE_CLASS_POWER,
    DEVICE_CLASS_VOLTAGE,
    STATE_CLASS_MEASUREMENT,
    STATE_CLASS_TOTAL_INCREASING,
    UNIT_AMPERE,
    UNIT_HERTZ,
    UNIT_KILOWATT_HOURS,
    UNIT_VOLT,
    UNIT_WATT,
)

CONF_CURRENT_REFERENCE = "current_reference"
CONF_ENERGY_REFERENCE = "energy_reference"
CONF_POWER_REFERENCE = "power_reference"
CONF_VOLTAGE_REFERENCE = "voltage_reference"
CONF_DIAGNOSTICS = "diagnostics"

OPTIONAL_SENSORS = {
    "apparent_power": ("set_apparent_power_sensor", "VA", 2),
    "power_factor": ("set_power_factor_sensor", "", 3),
    "nonactive_power": ("set_nonactive_power_sensor", "VA", 3),
    "raw_fast_current": ("set_raw_fast_current_sensor", "counts", 0),
    "raw_rms_current": ("set_raw_rms_current_sensor", "counts", 0),
    "raw_rms_voltage": ("set_raw_rms_voltage_sensor", "counts", 0),
    "raw_active_power": ("set_raw_active_power_sensor", "counts", 0),
    "raw_energy_counter": ("set_raw_energy_counter_sensor", "counts", 0),
    "raw_frequency": ("set_raw_frequency_sensor", "counts", 0),
    "raw_status_byte": ("set_raw_status_sensor", "", 0),
    "fast_current_ratio": ("set_fast_current_ratio_sensor", "", 3),
}

DIAGNOSTIC_COUNTERS = {
    "requests": ("set_requests_sensor", "requests"),
    "valid_packets": ("set_valid_packets_sensor", "packets"),
    "checksum_failures": ("set_checksum_failures_sensor", "failures"),
    "invalid_headers": ("set_invalid_headers_sensor", "failures"),
    "partial_timeouts": ("set_partial_timeouts_sensor", "timeouts"),
    "missing_response_timeouts": ("set_missing_timeouts_sensor", "timeouts"),
    "discarded_rx_bytes": ("set_discarded_rx_bytes_sensor", "bytes"),
    "inconsistencies": ("set_inconsistencies_sensor", "events"),
}

DEPENDENCIES = ["uart"]

bl0942_ns = cg.esphome_ns.namespace("bl0942")
BL0942 = bl0942_ns.class_("BL0942", cg.PollingComponent, uart.UARTDevice)

LineFrequency = bl0942_ns.enum("LineFrequency")
LINE_FREQS = {
    50: LineFrequency.LINE_FREQUENCY_50HZ,
    60: LineFrequency.LINE_FREQUENCY_60HZ,
}

CONFIG_SCHEMA = (
    cv.Schema(
        {
            cv.GenerateID(): cv.declare_id(BL0942),
            cv.Optional(CONF_VOLTAGE): sensor.sensor_schema(
                unit_of_measurement=UNIT_VOLT,
                accuracy_decimals=1,
                device_class=DEVICE_CLASS_VOLTAGE,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            cv.Optional(CONF_CURRENT): sensor.sensor_schema(
                unit_of_measurement=UNIT_AMPERE,
                accuracy_decimals=2,
                device_class=DEVICE_CLASS_CURRENT,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            cv.Optional(CONF_POWER): sensor.sensor_schema(
                unit_of_measurement=UNIT_WATT,
                accuracy_decimals=1,
                device_class=DEVICE_CLASS_POWER,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            cv.Optional(CONF_ENERGY): sensor.sensor_schema(
                unit_of_measurement=UNIT_KILOWATT_HOURS,
                accuracy_decimals=3,
                device_class=DEVICE_CLASS_ENERGY,
                state_class=STATE_CLASS_TOTAL_INCREASING,
            ),
            cv.Optional(CONF_FREQUENCY): sensor.sensor_schema(
                unit_of_measurement=UNIT_HERTZ,
                accuracy_decimals=2,
                device_class=DEVICE_CLASS_FREQUENCY,
                state_class=STATE_CLASS_MEASUREMENT,
            ),
            **{
                cv.Optional(key): sensor.sensor_schema(
                    unit_of_measurement=unit,
                    accuracy_decimals=decimals,
                    state_class=STATE_CLASS_MEASUREMENT,
                )
                for key, (_, unit, decimals) in OPTIONAL_SENSORS.items()
            },
            cv.Optional(CONF_DIAGNOSTICS): cv.Schema(
                {
                    **{
                        cv.Optional(key): sensor.sensor_schema(
                            unit_of_measurement=unit,
                            accuracy_decimals=0,
                            state_class=STATE_CLASS_TOTAL_INCREASING,
                        )
                        for key, (_, unit) in DIAGNOSTIC_COUNTERS.items()
                    },
                    cv.Optional("last_valid_age"): sensor.sensor_schema(
                        unit_of_measurement="s", accuracy_decimals=1, state_class=STATE_CLASS_MEASUREMENT
                    ),
                    cv.Optional("valid_packet_rate"): sensor.sensor_schema(
                        unit_of_measurement="Hz", accuracy_decimals=3, state_class=STATE_CLASS_MEASUREMENT
                    ),
                    cv.Optional("measurement_valid"): binary_sensor.binary_sensor_schema(),
                    cv.Optional("last_energy_pulse_reverse"): binary_sensor.binary_sensor_schema(),
                    cv.Optional("anti_creep"): binary_sensor.binary_sensor_schema(),
                }
            ),
            cv.Optional(CONF_LINE_FREQUENCY, default="50HZ"): cv.All(
                cv.frequency,
                cv.enum(
                    LINE_FREQS,
                    int=True,
                ),
            ),
            cv.Optional(CONF_ADDRESS, default=0): cv.int_range(min=0, max=3),
            cv.Optional(CONF_RESET, default=True): cv.boolean,
            cv.Optional(CONF_CURRENT_REFERENCE): cv.float_,
            cv.Optional(CONF_ENERGY_REFERENCE): cv.float_,
            cv.Optional(CONF_POWER_REFERENCE): cv.float_,
            cv.Optional(CONF_VOLTAGE_REFERENCE): cv.float_,
        }
    )
    .extend(cv.polling_component_schema("60s"))
    .extend(uart.UART_DEVICE_SCHEMA)
)


async def to_code(config):
    var = cg.new_Pvariable(config[CONF_ID])
    await cg.register_component(var, config)
    await uart.register_uart_device(var, config)

    if voltage_config := config.get(CONF_VOLTAGE):
        sens = await sensor.new_sensor(voltage_config)
        cg.add(var.set_voltage_sensor(sens))
    if current_config := config.get(CONF_CURRENT):
        sens = await sensor.new_sensor(current_config)
        cg.add(var.set_current_sensor(sens))
    if power_config := config.get(CONF_POWER):
        sens = await sensor.new_sensor(power_config)
        cg.add(var.set_power_sensor(sens))
    if energy_config := config.get(CONF_ENERGY):
        sens = await sensor.new_sensor(energy_config)
        cg.add(var.set_energy_sensor(sens))
    if frequency_config := config.get(CONF_FREQUENCY):
        sens = await sensor.new_sensor(frequency_config)
        cg.add(var.set_frequency_sensor(sens))
    for key, (setter, _, _) in OPTIONAL_SENSORS.items():
        if sensor_config := config.get(key):
            sens = await sensor.new_sensor(sensor_config)
            cg.add(getattr(var, setter)(sens))
    if diagnostics_config := config.get(CONF_DIAGNOSTICS):
        for key, (setter, _) in DIAGNOSTIC_COUNTERS.items():
            if sensor_config := diagnostics_config.get(key):
                sens = await sensor.new_sensor(sensor_config)
                cg.add(getattr(var, setter)(sens))
        if age_config := diagnostics_config.get("last_valid_age"):
            cg.add(var.set_last_valid_age_sensor(await sensor.new_sensor(age_config)))
        if rate_config := diagnostics_config.get("valid_packet_rate"):
            cg.add(var.set_valid_packet_rate_sensor(await sensor.new_sensor(rate_config)))
        for key, setter in (
            ("measurement_valid", "set_measurement_valid_sensor"),
            ("last_energy_pulse_reverse", "set_last_energy_pulse_reverse_sensor"),
            ("anti_creep", "set_anti_creep_sensor"),
        ):
            if binary_config := diagnostics_config.get(key):
                sens = await binary_sensor.new_binary_sensor(binary_config)
                cg.add(getattr(var, setter)(sens))
    cg.add(var.set_line_freq(config[CONF_LINE_FREQUENCY]))
    cg.add(var.set_address(config[CONF_ADDRESS]))
    cg.add(var.set_reset(config[CONF_RESET]))
    if (current_reference := config.get(CONF_CURRENT_REFERENCE, None)) is not None:
        cg.add(var.set_current_reference(current_reference))
    if (voltage_reference := config.get(CONF_VOLTAGE_REFERENCE, None)) is not None:
        cg.add(var.set_voltage_reference(voltage_reference))
    if (power_reference := config.get(CONF_POWER_REFERENCE, None)) is not None:
        cg.add(var.set_power_reference(power_reference))
    if (energy_reference := config.get(CONF_ENERGY_REFERENCE, None)) is not None:
        cg.add(var.set_energy_reference(energy_reference))
