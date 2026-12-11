#include "bl0942.h"
#include "esphome/core/log.h"
#include <cinttypes>

// Datasheet: https://www.belling.com.cn/media/file_object/bel_product/BL0942/datasheet/BL0942_V1.06_en.pdf

namespace esphome::bl0942 {

static const char *const TAG = "bl0942";

static const uint8_t BL0942_READ_COMMAND = 0x58;
static const uint8_t BL0942_FULL_PACKET = 0xAA;

static const uint8_t BL0942_WRITE_COMMAND = 0xA8;

static const uint8_t BL0942_REG_I_RMSOS = 0x12;
static const uint8_t BL0942_REG_WA_CREEP = 0x14;
static const uint8_t BL0942_REG_I_FAST_RMS_TH = 0x15;
static const uint8_t BL0942_REG_I_FAST_RMS_CYC = 0x16;
static const uint8_t BL0942_REG_FREQ_CYC = 0x17;
static const uint8_t BL0942_REG_OT_FUNX = 0x18;
static const uint8_t BL0942_REG_MODE = 0x19;
static const uint8_t BL0942_REG_SOFT_RESET = 0x1C;
static const uint8_t BL0942_REG_USR_WRPROT = 0x1D;
static const uint8_t BL0942_REG_TPS_CTRL = 0x1B;

static const uint32_t BL0942_REG_MODE_RESV = 0x03;
static const uint32_t BL0942_REG_MODE_CF_EN = 0x04;
static const uint32_t BL0942_REG_MODE_RMS_UPDATE_SEL = 0x08;
static const uint32_t BL0942_REG_MODE_FAST_RMS_SEL = 0x10;
static const uint32_t BL0942_REG_MODE_AC_FREQ_SEL = 0x20;
static const uint32_t BL0942_REG_MODE_CF_CNT_CLR_SEL = 0x40;
static const uint32_t BL0942_REG_MODE_CF_CNT_ADD_SEL = 0x80;
static const uint32_t BL0942_REG_MODE_UART_RATE_19200 = 0x200;
static const uint32_t BL0942_REG_MODE_UART_RATE_38400 = 0x300;
static const uint32_t BL0942_REG_MODE_DEFAULT =
    BL0942_REG_MODE_RESV | BL0942_REG_MODE_CF_EN | BL0942_REG_MODE_CF_CNT_ADD_SEL;

static const uint32_t BL0942_REG_SOFT_RESET_MAGIC = 0x5a5a5a;
static const uint32_t BL0942_REG_USR_WRPROT_MAGIC = 0x55;

// Preserve the pinned component's 200 ms response/partial-frame timeout.
static const uint32_t PKT_TIMEOUT_MS = 200;
static const uint32_t DIAGNOSTIC_PUBLISH_INTERVAL_MS = 1000;
static const uint32_t PACKET_RATE_WINDOW_MS = 60000;

void BL0942::loop() {
  const uint32_t now = millis();
  size_t avail = this->available();
  if (avail > 0) {
    this->response_bytes_seen_ = true;
  }
  if (avail > 0 && avail < protocol::FULL_PACKET_SIZE) {
    if (!this->rx_start_.has_value()) {
      this->rx_start_ = now;
    } else if (now - *this->rx_start_ > PKT_TIMEOUT_MS) {
      uint8_t discarded[protocol::FULL_PACKET_SIZE]{};
      ESP_LOGW(TAG, "BL0942 partial response timeout; discarding %zu bytes", avail);
      if (this->read_array(discarded, avail)) {
        this->partial_timeout_count_++;
        this->discarded_rx_bytes_count_ += static_cast<uint32_t>(avail);
      }
      this->rx_start_.reset();
      this->request_pending_ = false;
      this->response_bytes_seen_ = false;
      this->publish_diagnostic_counters_();
    }
  } else if (avail >= protocol::FULL_PACKET_SIZE) {
    uint8_t buffer[protocol::FULL_PACKET_SIZE]{};
    if (this->read_array(buffer, sizeof(buffer))) {
      this->rx_start_.reset();
      this->request_pending_ = false;
      this->response_bytes_seen_ = false;
      protocol::RawMeasurement packet{};
      switch (protocol::decode_full_packet(buffer, sizeof(buffer), this->address_, &packet)) {
        case protocol::DecodeError::CHECKSUM:
          this->checksum_failure_count_++;
          this->discarded_rx_bytes_count_ += protocol::FULL_PACKET_SIZE;
          ESP_LOGW(TAG, "BL0942 invalid checksum");
          this->publish_diagnostic_counters_();
          break;
        case protocol::DecodeError::HEADER:
          this->invalid_header_count_++;
          this->discarded_rx_bytes_count_ += protocol::FULL_PACKET_SIZE;
          ESP_LOGW(TAG, "BL0942 invalid packet header: 0x%02X", buffer[0]);
          this->publish_diagnostic_counters_();
          break;
        case protocol::DecodeError::PARTIAL:
          // The UART path reads exactly one complete frame; retained for defensive testing.
          break;
        case protocol::DecodeError::NONE:
          this->received_package_(packet);
          break;
      }
    }
  }
  if (avail == 0 && this->request_pending_ && now - this->request_started_ms_ > PKT_TIMEOUT_MS) {
    const auto timeout_kind = protocol::classify_timeout(this->response_bytes_seen_ ? 1 : 0);
    if (timeout_kind == protocol::ResponseTimeout::MISSING) {
      this->missing_response_timeout_count_++;
      ESP_LOGW(TAG, "BL0942 missing response timeout");
    } else {
      this->partial_timeout_count_++;
    }
    this->request_pending_ = false;
    this->response_bytes_seen_ = false;
    this->rx_start_.reset();
    this->publish_diagnostic_counters_();
  }
  this->update_diagnostics_(now);
}

void BL0942::write_reg_(uint8_t reg, uint32_t val) {
  uint8_t pkt[6];

  this->flush();
  pkt[0] = BL0942_WRITE_COMMAND | this->address_;
  pkt[1] = reg;
  pkt[2] = (val & 0xff);
  pkt[3] = (val >> 8) & 0xff;
  pkt[4] = (val >> 16) & 0xff;
  pkt[5] = (pkt[0] + pkt[1] + pkt[2] + pkt[3] + pkt[4]) ^ 0xff;
  this->write_array(pkt, 6);
  delay(1);
}

int BL0942::read_reg_(uint8_t reg) {
  union {
    uint8_t b[4];
    uint32_le_t le32;
  } resp;

  this->write_byte(BL0942_READ_COMMAND | this->address_);
  this->write_byte(reg);
  this->flush();
  if (this->read_array(resp.b, 4) &&
      resp.b[3] ==
          (uint8_t) ((BL0942_READ_COMMAND + this->address_ + reg + resp.b[0] + resp.b[1] + resp.b[2]) ^ 0xff)) {
    resp.b[3] = 0;
    return resp.le32;
  }
  return -1;
}

void BL0942::update() {
  const uint32_t now = millis();
  if (this->request_pending_ && now - this->request_started_ms_ > PKT_TIMEOUT_MS) {
    if (this->response_bytes_seen_)
      this->partial_timeout_count_++;
    else
      this->missing_response_timeout_count_++;
    this->request_pending_ = false;
    this->response_bytes_seen_ = false;
    this->publish_diagnostic_counters_();
  }
  this->request_count_++;
  this->request_started_ms_ = now;
  this->response_bytes_seen_ = false;
  this->request_pending_ = true;
  this->write_byte(BL0942_READ_COMMAND | this->address_);
  this->write_byte(BL0942_FULL_PACKET);
  this->publish_diagnostic_counters_();
}

void BL0942::setup() {
  // If either current or voltage references are set explicitly by the user,
  // calculate the power reference from it unless that is also explicitly set.
  if ((this->current_reference_set_ || this->voltage_reference_set_) && !this->power_reference_set_) {
    this->power_reference_ = (this->voltage_reference_ * this->current_reference_ * 3537.0f / 305978.0f) / 73989.0f;
    this->power_reference_set_ = true;
  }

  // Similarly for energy reference, if the power reference was set by the user
  // either implicitly or explicitly.
  if (this->power_reference_set_ && !this->energy_reference_set_) {
    this->energy_reference_ = this->power_reference_ * 3600000 / 419430.4f;
    this->energy_reference_set_ = true;
  }

  this->write_reg_(BL0942_REG_USR_WRPROT, BL0942_REG_USR_WRPROT_MAGIC);
  if (this->reset_)
    this->write_reg_(BL0942_REG_SOFT_RESET, BL0942_REG_SOFT_RESET_MAGIC);

  uint32_t mode = BL0942_REG_MODE_DEFAULT;
  mode |= BL0942_REG_MODE_RMS_UPDATE_SEL; /* 800ms refresh time */
  if (this->line_freq_ == LINE_FREQUENCY_60HZ)
    mode |= BL0942_REG_MODE_AC_FREQ_SEL;
  this->write_reg_(BL0942_REG_MODE, mode);

  this->write_reg_(BL0942_REG_USR_WRPROT, 0);

  if (static_cast<uint32_t>(this->read_reg_(BL0942_REG_MODE)) != mode)
    this->status_set_warning(LOG_STR("BL0942 setup failed!"));

  this->flush();
  const uint32_t now = millis();
  this->rate_window_started_ms_ = now;
  this->last_diagnostic_publish_ms_ = now;
  if (this->measurement_valid_sensor_ != nullptr)
    this->measurement_valid_sensor_->publish_state(false);
  if (this->last_valid_age_sensor_ != nullptr)
    this->last_valid_age_sensor_->publish_state(NAN);
  if (this->valid_packet_rate_sensor_ != nullptr)
    this->valid_packet_rate_sensor_->publish_state(NAN);
  this->publish_diagnostic_counters_();
}

void BL0942::received_package_(const protocol::RawMeasurement &data) {
  MeasurementSnapshot snapshot;
  snapshot.acquisition_time_ms = millis();
  snapshot.sequence = ++this->measurement_sequence_;
  snapshot.raw_i_rms = data.i_rms;
  snapshot.raw_v_rms = data.v_rms;
  snapshot.raw_i_fast_rms = data.i_fast_rms;
  snapshot.raw_watt = data.watt;
  snapshot.raw_cf_cnt = data.cf_cnt;
  snapshot.raw_frequency = data.frequency;
  snapshot.raw_status = data.status;
  snapshot.voltage_v = static_cast<float>(data.v_rms) / this->voltage_reference_;
  snapshot.current_a = static_cast<float>(data.i_rms) / this->current_reference_;
  snapshot.active_power_w = static_cast<float>(data.watt) / this->power_reference_;
  snapshot.energy_kwh = static_cast<float>(data.cf_cnt) / this->energy_reference_;
  snapshot.frequency_hz = protocol::frequency_hz(data.frequency);
  snapshot.last_energy_pulse_reverse = (data.status & protocol::STATUS_LAST_ENERGY_PULSE_REVERSE) != 0;
  snapshot.anti_creep = (data.status & protocol::STATUS_ANTI_CREEP) != 0;
  snapshot.derived = protocol::derive(snapshot.voltage_v, snapshot.current_a, snapshot.active_power_w,
                                      data.i_rms, data.i_fast_rms, snapshot.anti_creep);
  snapshot.valid = true;

  this->last_snapshot_ = snapshot;
  this->has_snapshot_ = true;
  this->has_valid_measurement_ = true;
  this->last_valid_measurement_ms_ = snapshot.acquisition_time_ms;
  this->stale_derived_invalidated_ = false;
  this->request_pending_ = false;
  this->response_bytes_seen_ = false;
  this->valid_packet_count_++;
  this->rate_window_packets_++;
  if (snapshot.derived.inconsistent)
    this->inconsistency_count_++;

  // Preserve the original entities' order and callbacks. New optional entities
  // are published only after the existing five have been updated.
  if (voltage_sensor_ != nullptr) {
    voltage_sensor_->publish_state(snapshot.voltage_v);
  }
  if (current_sensor_ != nullptr) {
    current_sensor_->publish_state(snapshot.current_a);
  }
  if (power_sensor_ != nullptr) {
    power_sensor_->publish_state(snapshot.active_power_w);
  }
  if (energy_sensor_ != nullptr) {
    energy_sensor_->publish_state(snapshot.energy_kwh);
  }
  if (frequency_sensor_ != nullptr) {
    frequency_sensor_->publish_state(snapshot.frequency_hz);
  }

  if (this->apparent_power_sensor_ != nullptr)
    this->apparent_power_sensor_->publish_state(snapshot.derived.apparent_power_valid ? snapshot.derived.apparent_power_va : NAN);
  if (this->power_factor_sensor_ != nullptr)
    this->power_factor_sensor_->publish_state(snapshot.derived.power_factor_valid ? snapshot.derived.power_factor : NAN);
  if (this->nonactive_power_sensor_ != nullptr)
    this->nonactive_power_sensor_->publish_state(snapshot.derived.nonactive_power_valid ? snapshot.derived.nonactive_power_va : NAN);
  if (this->raw_fast_current_sensor_ != nullptr)
    this->raw_fast_current_sensor_->publish_state(static_cast<float>(snapshot.raw_i_fast_rms));
  if (this->raw_rms_current_sensor_ != nullptr)
    this->raw_rms_current_sensor_->publish_state(static_cast<float>(snapshot.raw_i_rms));
  if (this->raw_rms_voltage_sensor_ != nullptr)
    this->raw_rms_voltage_sensor_->publish_state(static_cast<float>(snapshot.raw_v_rms));
  if (this->raw_active_power_sensor_ != nullptr)
    this->raw_active_power_sensor_->publish_state(static_cast<float>(snapshot.raw_watt));
  if (this->raw_energy_counter_sensor_ != nullptr)
    this->raw_energy_counter_sensor_->publish_state(static_cast<float>(snapshot.raw_cf_cnt));
  if (this->raw_frequency_sensor_ != nullptr)
    this->raw_frequency_sensor_->publish_state(static_cast<float>(snapshot.raw_frequency));
  if (this->raw_status_sensor_ != nullptr)
    this->raw_status_sensor_->publish_state(static_cast<float>(snapshot.raw_status));
  if (this->fast_current_ratio_sensor_ != nullptr)
    this->fast_current_ratio_sensor_->publish_state(snapshot.derived.fast_current_ratio_valid ? snapshot.derived.fast_current_ratio : NAN);
  if (this->last_energy_pulse_reverse_sensor_ != nullptr)
    this->last_energy_pulse_reverse_sensor_->publish_state(snapshot.last_energy_pulse_reverse);
  if (this->anti_creep_sensor_ != nullptr)
    this->anti_creep_sensor_->publish_state(snapshot.anti_creep);
  if (this->measurement_valid_sensor_ != nullptr)
    if (!this->measurement_valid_state_) {
      this->measurement_valid_sensor_->publish_state(true);
      this->measurement_valid_state_ = true;
    }

  this->status_clear_warning();
  this->publish_diagnostic_counters_();
  ESP_LOGV(TAG, "BL0942: U %fV, I %fA, P %fW, Cnt %" PRIu32 ", ∫P %fkWh, frequency %fHz, status 0x%02X",
           snapshot.voltage_v, snapshot.current_a, snapshot.active_power_w, snapshot.raw_cf_cnt, snapshot.energy_kwh,
           snapshot.frequency_hz, snapshot.raw_status);
}

uint32_t BL0942::stale_timeout_ms_() const {
  const uint32_t update_interval = this->get_update_interval();
  const uint32_t three_intervals = update_interval > UINT32_MAX / 3 ? UINT32_MAX : update_interval * 3;
  return std::max(protocol::STALE_TIMEOUT_FLOOR_MS, three_intervals);
}

void BL0942::publish_diagnostic_counters_() {
  if (this->requests_sensor_ != nullptr)
    this->requests_sensor_->publish_state(static_cast<float>(this->request_count_));
  if (this->valid_packets_sensor_ != nullptr)
    this->valid_packets_sensor_->publish_state(static_cast<float>(this->valid_packet_count_));
  if (this->checksum_failures_sensor_ != nullptr)
    this->checksum_failures_sensor_->publish_state(static_cast<float>(this->checksum_failure_count_));
  if (this->invalid_headers_sensor_ != nullptr)
    this->invalid_headers_sensor_->publish_state(static_cast<float>(this->invalid_header_count_));
  if (this->partial_timeouts_sensor_ != nullptr)
    this->partial_timeouts_sensor_->publish_state(static_cast<float>(this->partial_timeout_count_));
  if (this->missing_timeouts_sensor_ != nullptr)
    this->missing_timeouts_sensor_->publish_state(static_cast<float>(this->missing_response_timeout_count_));
  if (this->discarded_rx_bytes_sensor_ != nullptr)
    this->discarded_rx_bytes_sensor_->publish_state(static_cast<float>(this->discarded_rx_bytes_count_));
  if (this->inconsistencies_sensor_ != nullptr)
    this->inconsistencies_sensor_->publish_state(static_cast<float>(this->inconsistency_count_));
}

void BL0942::update_diagnostics_(uint32_t now_ms) {
  const bool stale = !this->has_valid_measurement_ ||
                     protocol::is_stale(now_ms, this->last_valid_measurement_ms_, this->stale_timeout_ms_());
  if (this->measurement_valid_sensor_ != nullptr && this->measurement_valid_state_ != !stale) {
    this->measurement_valid_sensor_->publish_state(!stale);
    this->measurement_valid_state_ = !stale;
  }

  if (this->last_valid_age_sensor_ != nullptr) {
    const float age_seconds = this->has_valid_measurement_
                                  ? static_cast<float>(static_cast<uint32_t>(now_ms - this->last_valid_measurement_ms_)) / 1000.0f
                                  : NAN;
    if (now_ms - this->last_diagnostic_publish_ms_ >= DIAGNOSTIC_PUBLISH_INTERVAL_MS)
      this->last_valid_age_sensor_->publish_state(age_seconds);
  }

  if (stale && !this->stale_derived_invalidated_) {
    if (this->apparent_power_sensor_ != nullptr)
      this->apparent_power_sensor_->publish_state(NAN);
    if (this->power_factor_sensor_ != nullptr)
      this->power_factor_sensor_->publish_state(NAN);
    if (this->nonactive_power_sensor_ != nullptr)
      this->nonactive_power_sensor_->publish_state(NAN);
    if (this->fast_current_ratio_sensor_ != nullptr)
      this->fast_current_ratio_sensor_->publish_state(NAN);
    this->stale_derived_invalidated_ = true;
  }

  if (now_ms - this->rate_window_started_ms_ >= PACKET_RATE_WINDOW_MS) {
    const uint32_t elapsed_ms = now_ms - this->rate_window_started_ms_;
    if (this->valid_packet_rate_sensor_ != nullptr) {
      const float rate_hz = elapsed_ms == 0 ? NAN :
          static_cast<float>(this->rate_window_packets_) * 1000.0f / static_cast<float>(elapsed_ms);
      this->valid_packet_rate_sensor_->publish_state(rate_hz);
    }
    this->rate_window_packets_ = 0;
    this->rate_window_started_ms_ = now_ms;
  }

  if (now_ms - this->last_diagnostic_publish_ms_ >= DIAGNOSTIC_PUBLISH_INTERVAL_MS)
    this->last_diagnostic_publish_ms_ = now_ms;
}

void BL0942::dump_config() {  // NOLINT(readability-function-cognitive-complexity)
  ESP_LOGCONFIG(TAG,
                "BL0942:\n"
                "  Reset: %s\n"
                "  Address: %d\n"
                "  Nominal line frequency: %d Hz\n"
                "  Current reference: %f\n"
                "  Energy reference: %f\n"
                "  Power reference: %f\n"
                "  Voltage reference: %f",
                TRUEFALSE(this->reset_), this->address_, this->line_freq_, this->current_reference_,
                this->energy_reference_, this->power_reference_, this->voltage_reference_);
  LOG_SENSOR("", "Voltage", this->voltage_sensor_);
  LOG_SENSOR("", "Current", this->current_sensor_);
  LOG_SENSOR("", "Power", this->power_sensor_);
  LOG_SENSOR("", "Energy", this->energy_sensor_);
  LOG_SENSOR("", "Frequency", this->frequency_sensor_);
  LOG_SENSOR("", "Apparent Power", this->apparent_power_sensor_);
  LOG_SENSOR("", "Power Factor", this->power_factor_sensor_);
  LOG_SENSOR("", "Nonactive Power", this->nonactive_power_sensor_);
}

}  // namespace esphome::bl0942
