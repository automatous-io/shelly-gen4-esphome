#pragma once

#include "esphome/core/component.h"
#include "esphome/core/datatypes.h"
#include "esphome/components/uart/uart.h"
#include "esphome/components/sensor/sensor.h"
#include "esphome/components/binary_sensor/binary_sensor.h"
#include "bl0942_protocol.h"

namespace esphome::bl0942 {

// The BL0942 IC is "calibration-free", which means that it doesn't care
// at all about calibration, and that's left to software. It measures a
// voltage differential on its IP/IN pins which linearly proportional to
// the current flow, and another on its VP pin which is proportional to
// the line voltage. It never knows the actual calibration; the values
// it reports are solely in terms of those inputs.
//
// The datasheet refers to the input voltages as I(A) and V(V), both
// in millivolts. It measures them against a reference voltage Vref,
// which is typically 1.218V (but that absolute value is meaningless
// without the actual calibration anyway).
//
// The reported I_RMS value is 305978 I(A)/Vref, and the reported V_RMS
// value is 73989 V(V)/Vref. So we can calibrate those by applying a
// simple meter with a resistive load.
//
// The chip also measures the phase difference between voltage and
// current, and uses it to calculate the power factor (cos φ). It
// reports the WATT value of 3537 * I_RMS * V_RMS * cos φ).
//
// It also integrates total energy based on the WATT value. The time for
// one CF_CNT pulse is 1638.4*256 / WATT.
//
// So... how do we calibrate that?
//
// Using a simple resistive load and an external meter, we can measure
// the true voltage and current for a given V_RMS and I_RMS reading,
// to calculate BL0942_UREF and BL0942_IREF. Those are in units of
// "305978 counts per amp" or "73989 counts per volt" respectively.
//
// We can derive BL0942_PREF from those. Let's eliminate the weird
// factors and express the calibration in plain counts per volt/amp:
// UREF1 = UREF/73989, IREF1 = IREF/305978.
//
// Next... the true power in Watts is V * I * cos φ, so that's equal
// to WATT/3537 * IREF1 * UREF1. Which means
// BL0942_PREF = BL0942_UREF * BL0942_IREF * 3537 / 305978 / 73989.
//
// Finally the accumulated energy. The period of a CF_CNT count is
// 1638.4*256 / WATT seconds, or 419230.4 / WATT seconds. Which means
// the energy represented by a CN_CNT pulse is 419230.4 WATT-seconds.
// Factoring in the calibration, that's 419230.4 / BL0942_PREF actual
// Watt-seconds (or Joules, as the physicists like to call them).
//
// But we're not being physicists today; we we're being engineers, so
// we want to convert to kWh instead. Which we do by dividing by 1000
// and then by 3600, so the energy in kWh is
// CF_CNT * 419230.4 / BL0942_PREF / 3600000
//
// Which makes BL0952_EREF = BL0942_PREF * 3600000 / 419430.4

static const float BL0942_PREF = 623.0270705;  // calculated using UREF and IREF
static const float BL0942_UREF = 15883.34116;  // calculated for (390k x 5 / 510R) voltage divider
static const float BL0942_IREF = 251065.6814;  // calculated for 1mR shunt
static const float BL0942_EREF = 5347.484240;  // calculated using UREF and IREF

struct MeasurementSnapshot {
  uint32_t acquisition_time_ms{0};  // ESP32 monotonic uptime clock; wraps modulo 2^32.
  uint32_t sequence{0};
  uint32_t raw_i_rms{0};
  uint32_t raw_v_rms{0};
  uint32_t raw_i_fast_rms{0};
  int32_t raw_watt{0};
  uint32_t raw_cf_cnt{0};
  uint16_t raw_frequency{0};
  uint8_t raw_status{0};
  float voltage_v{NAN};
  float current_a{NAN};
  float active_power_w{NAN};
  float energy_kwh{NAN};
  float frequency_hz{NAN};
  protocol::DerivedValues derived{};
  bool last_energy_pulse_reverse{false};
  bool anti_creep{false};
  bool valid{false};
};

enum LineFrequency : uint8_t {
  LINE_FREQUENCY_50HZ = 50,
  LINE_FREQUENCY_60HZ = 60,
};

class BL0942 final : public PollingComponent, public uart::UARTDevice {
 public:
  void set_voltage_sensor(sensor::Sensor *voltage_sensor) { this->voltage_sensor_ = voltage_sensor; }
  void set_current_sensor(sensor::Sensor *current_sensor) { this->current_sensor_ = current_sensor; }
  void set_power_sensor(sensor::Sensor *power_sensor) { this->power_sensor_ = power_sensor; }
  void set_energy_sensor(sensor::Sensor *energy_sensor) { this->energy_sensor_ = energy_sensor; }
  void set_frequency_sensor(sensor::Sensor *frequency_sensor) { this->frequency_sensor_ = frequency_sensor; }
  void set_apparent_power_sensor(sensor::Sensor *s) { this->apparent_power_sensor_ = s; }
  void set_power_factor_sensor(sensor::Sensor *s) { this->power_factor_sensor_ = s; }
  void set_nonactive_power_sensor(sensor::Sensor *s) { this->nonactive_power_sensor_ = s; }
  void set_raw_fast_current_sensor(sensor::Sensor *s) { this->raw_fast_current_sensor_ = s; }
  void set_raw_rms_current_sensor(sensor::Sensor *s) { this->raw_rms_current_sensor_ = s; }
  void set_raw_rms_voltage_sensor(sensor::Sensor *s) { this->raw_rms_voltage_sensor_ = s; }
  void set_raw_active_power_sensor(sensor::Sensor *s) { this->raw_active_power_sensor_ = s; }
  void set_raw_energy_counter_sensor(sensor::Sensor *s) { this->raw_energy_counter_sensor_ = s; }
  void set_raw_frequency_sensor(sensor::Sensor *s) { this->raw_frequency_sensor_ = s; }
  void set_raw_status_sensor(sensor::Sensor *s) { this->raw_status_sensor_ = s; }
  void set_fast_current_ratio_sensor(sensor::Sensor *s) { this->fast_current_ratio_sensor_ = s; }

  void set_requests_sensor(sensor::Sensor *s) { this->requests_sensor_ = s; }
  void set_valid_packets_sensor(sensor::Sensor *s) { this->valid_packets_sensor_ = s; }
  void set_checksum_failures_sensor(sensor::Sensor *s) { this->checksum_failures_sensor_ = s; }
  void set_invalid_headers_sensor(sensor::Sensor *s) { this->invalid_headers_sensor_ = s; }
  void set_partial_timeouts_sensor(sensor::Sensor *s) { this->partial_timeouts_sensor_ = s; }
  void set_missing_timeouts_sensor(sensor::Sensor *s) { this->missing_timeouts_sensor_ = s; }
  void set_discarded_rx_bytes_sensor(sensor::Sensor *s) { this->discarded_rx_bytes_sensor_ = s; }
  void set_inconsistencies_sensor(sensor::Sensor *s) { this->inconsistencies_sensor_ = s; }
  void set_last_valid_age_sensor(sensor::Sensor *s) { this->last_valid_age_sensor_ = s; }
  void set_valid_packet_rate_sensor(sensor::Sensor *s) { this->valid_packet_rate_sensor_ = s; }
  void set_measurement_valid_sensor(binary_sensor::BinarySensor *s) { this->measurement_valid_sensor_ = s; }
  void set_last_energy_pulse_reverse_sensor(binary_sensor::BinarySensor *s) {
    this->last_energy_pulse_reverse_sensor_ = s;
  }
  void set_anti_creep_sensor(binary_sensor::BinarySensor *s) { this->anti_creep_sensor_ = s; }
  void set_line_freq(LineFrequency freq) { this->line_freq_ = freq; }
  void set_address(uint8_t address) { this->address_ = address; }
  void set_reset(bool reset) { this->reset_ = reset; }
  void set_current_reference(float current_ref) {
    this->current_reference_ = current_ref;
    this->current_reference_set_ = true;
  }
  void set_energy_reference(float energy_ref) {
    this->energy_reference_ = energy_ref;
    this->energy_reference_set_ = true;
  }
  void set_power_reference(float power_ref) {
    this->power_reference_ = power_ref;
    this->power_reference_set_ = true;
  }
  void set_voltage_reference(float voltage_ref) {
    this->voltage_reference_ = voltage_ref;
    this->voltage_reference_set_ = true;
  }

  void loop() override;
  void update() override;
  void setup() override;
  void dump_config() override;

 protected:
  sensor::Sensor *voltage_sensor_{nullptr};
  sensor::Sensor *current_sensor_{nullptr};
  // NB This may be negative as the circuits is seemingly able to measure
  // power in both directions
  sensor::Sensor *power_sensor_{nullptr};
  sensor::Sensor *energy_sensor_{nullptr};
  sensor::Sensor *frequency_sensor_{nullptr};
  sensor::Sensor *apparent_power_sensor_{nullptr};
  sensor::Sensor *power_factor_sensor_{nullptr};
  sensor::Sensor *nonactive_power_sensor_{nullptr};
  sensor::Sensor *raw_fast_current_sensor_{nullptr};
  sensor::Sensor *raw_rms_current_sensor_{nullptr};
  sensor::Sensor *raw_rms_voltage_sensor_{nullptr};
  sensor::Sensor *raw_active_power_sensor_{nullptr};
  sensor::Sensor *raw_energy_counter_sensor_{nullptr};
  sensor::Sensor *raw_frequency_sensor_{nullptr};
  sensor::Sensor *raw_status_sensor_{nullptr};
  sensor::Sensor *fast_current_ratio_sensor_{nullptr};
  sensor::Sensor *requests_sensor_{nullptr};
  sensor::Sensor *valid_packets_sensor_{nullptr};
  sensor::Sensor *checksum_failures_sensor_{nullptr};
  sensor::Sensor *invalid_headers_sensor_{nullptr};
  sensor::Sensor *partial_timeouts_sensor_{nullptr};
  sensor::Sensor *missing_timeouts_sensor_{nullptr};
  sensor::Sensor *discarded_rx_bytes_sensor_{nullptr};
  sensor::Sensor *inconsistencies_sensor_{nullptr};
  sensor::Sensor *last_valid_age_sensor_{nullptr};
  sensor::Sensor *valid_packet_rate_sensor_{nullptr};
  binary_sensor::BinarySensor *measurement_valid_sensor_{nullptr};
  binary_sensor::BinarySensor *last_energy_pulse_reverse_sensor_{nullptr};
  binary_sensor::BinarySensor *anti_creep_sensor_{nullptr};

  // Divide by this to turn into Watt
  float power_reference_ = BL0942_PREF;
  bool power_reference_set_ = false;
  // Divide by this to turn into Volt
  float voltage_reference_ = BL0942_UREF;
  bool voltage_reference_set_ = false;
  // Divide by this to turn into Ampere
  float current_reference_ = BL0942_IREF;
  bool current_reference_set_ = false;
  // Divide by this to turn into kWh
  float energy_reference_ = BL0942_EREF;
  bool energy_reference_set_ = false;
  uint8_t address_ = 0;
  bool reset_ = false;
  LineFrequency line_freq_ = LINE_FREQUENCY_50HZ;
  optional<uint32_t> rx_start_{};
  MeasurementSnapshot last_snapshot_{};
  bool has_snapshot_{false};
  bool has_valid_measurement_{false};
  bool measurement_valid_state_{false};
  bool request_pending_{false};
  bool response_bytes_seen_{false};
  bool stale_derived_invalidated_{false};
  uint32_t request_started_ms_{0};
  uint32_t last_valid_measurement_ms_{0};
  uint32_t last_diagnostic_publish_ms_{0};
  uint32_t rate_window_started_ms_{0};
  uint32_t rate_window_packets_{0};
  uint32_t measurement_sequence_{0};
  uint32_t request_count_{0};
  uint32_t valid_packet_count_{0};
  uint32_t checksum_failure_count_{0};
  uint32_t invalid_header_count_{0};
  uint32_t partial_timeout_count_{0};
  uint32_t missing_response_timeout_count_{0};
  uint32_t discarded_rx_bytes_count_{0};
  uint32_t inconsistency_count_{0};

  int read_reg_(uint8_t reg);
  void write_reg_(uint8_t reg, uint32_t val);
  void received_package_(const protocol::RawMeasurement &data);
  void publish_diagnostic_counters_();
  void update_diagnostics_(uint32_t now_ms);
  uint32_t stale_timeout_ms_() const;
};
}  // namespace esphome::bl0942
