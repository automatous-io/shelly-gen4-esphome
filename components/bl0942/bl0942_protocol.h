#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <cstdint>

namespace esphome::bl0942::protocol {

constexpr size_t FULL_PACKET_SIZE = 23;
constexpr uint8_t READ_COMMAND = 0x58;
constexpr uint8_t PACKET_HEADER = 0x55;
constexpr uint8_t STATUS_LAST_ENERGY_PULSE_REVERSE = 0x01;
constexpr uint8_t STATUS_ANTI_CREEP = 0x02;
constexpr uint32_t STALE_TIMEOUT_FLOOR_MS = 30000;
constexpr float MIN_APPARENT_POWER_VA = 0.1f;
constexpr float MIN_CURRENT_FOR_FAST_RATIO_A = 0.1f;
constexpr float APPARENT_POWER_TOLERANCE_ABSOLUTE_VA = 1.0f;
constexpr float APPARENT_POWER_TOLERANCE_FRACTION = 0.02f;

struct RawMeasurement {
  uint32_t i_rms{0};
  uint32_t v_rms{0};
  uint32_t i_fast_rms{0};
  int32_t watt{0};
  uint32_t cf_cnt{0};
  uint16_t frequency{0};
  uint8_t status{0};
};

enum class DecodeError : uint8_t { NONE, PARTIAL, CHECKSUM, HEADER };
enum class ResponseTimeout : uint8_t { MISSING, INCOMPLETE };

inline uint32_t read_u24_le(const uint8_t *bytes) {
  return static_cast<uint32_t>(bytes[0]) | (static_cast<uint32_t>(bytes[1]) << 8) |
         (static_cast<uint32_t>(bytes[2]) << 16);
}

inline int32_t sign_extend_24(uint32_t value) {
  value &= 0xFFFFFF;
  return (value & 0x800000) != 0 ? static_cast<int32_t>(value) - 0x1000000 : static_cast<int32_t>(value);
}

inline int32_t sign_extend_20(uint32_t value) {
  value &= 0xFFFFF;
  return (value & 0x80000) != 0 ? static_cast<int32_t>(value) - 0x100000 : static_cast<int32_t>(value);
}

inline float frequency_hz(uint16_t raw) { return raw == 0 ? NAN : 1000000.0f / static_cast<float>(raw); }

inline uint8_t expected_checksum(const uint8_t *packet, uint8_t address) {
  uint8_t checksum = READ_COMMAND | address;
  for (size_t i = 0; i < FULL_PACKET_SIZE - 1; i++)
    checksum = static_cast<uint8_t>(checksum + packet[i]);
  return static_cast<uint8_t>(checksum ^ 0xFF);
}

inline DecodeError decode_full_packet(const uint8_t *packet, size_t length, uint8_t address, RawMeasurement *raw) {
  if (packet == nullptr || raw == nullptr || length < FULL_PACKET_SIZE)
    return DecodeError::PARTIAL;
  if (expected_checksum(packet, address) != packet[22])
    return DecodeError::CHECKSUM;
  if (packet[0] != PACKET_HEADER)
    return DecodeError::HEADER;

  raw->i_rms = read_u24_le(packet + 1);
  raw->v_rms = read_u24_le(packet + 4);
  raw->i_fast_rms = read_u24_le(packet + 7);
  raw->watt = sign_extend_24(read_u24_le(packet + 10));
  raw->cf_cnt = read_u24_le(packet + 13);
  raw->frequency = static_cast<uint16_t>(packet[16]) | (static_cast<uint16_t>(packet[17]) << 8);
  raw->status = packet[19];  // The complete 10-bit STATUS register is not in this packet.
  return DecodeError::NONE;
}

inline ResponseTimeout classify_timeout(size_t received_bytes) {
  return received_bytes == 0 ? ResponseTimeout::MISSING : ResponseTimeout::INCOMPLETE;
}

inline bool is_stale(uint32_t now_ms, uint32_t last_valid_ms, uint32_t timeout_ms) {
  return static_cast<uint32_t>(now_ms - last_valid_ms) > timeout_ms;
}

struct DerivedValues {
  float apparent_power_va{NAN};
  float power_factor{NAN};
  float nonactive_power_va{NAN};
  float fast_current_ratio{NAN};
  bool apparent_power_valid{false};
  bool power_factor_valid{false};
  bool nonactive_power_valid{false};
  bool fast_current_ratio_valid{false};
  bool inconsistent{false};
  bool grossly_inconsistent{false};
};

inline DerivedValues derive(float voltage_v, float current_a, float active_power_w, uint32_t i_rms_raw,
                            uint32_t i_fast_rms_raw, bool anti_creep) {
  DerivedValues out;
  if (anti_creep || !std::isfinite(voltage_v) || !std::isfinite(current_a) || voltage_v < 0.0f || current_a < 0.0f)
    return out;

  const float apparent = voltage_v * current_a;
  if (!std::isfinite(apparent))
    return out;
  out.apparent_power_va = apparent;
  out.apparent_power_valid = true;

  if (current_a >= MIN_CURRENT_FOR_FAST_RATIO_A && i_rms_raw != 0) {
    out.fast_current_ratio = static_cast<float>(i_fast_rms_raw) / static_cast<float>(i_rms_raw);
    out.fast_current_ratio_valid = std::isfinite(out.fast_current_ratio);
  }

  if (!std::isfinite(active_power_w))
    return out;
  const float abs_power = std::fabs(active_power_w);
  const float excess = abs_power - apparent;
  const float tolerance = std::max(APPARENT_POWER_TOLERANCE_ABSOLUTE_VA,
                                   APPARENT_POWER_TOLERANCE_FRACTION * apparent);
  out.inconsistent = excess > 0.0f;
  out.grossly_inconsistent = excess > tolerance;
  if (out.grossly_inconsistent)
    return out;

  // Values just outside the physical bound remain observable as inconsistent,
  // but are bounded for user-facing derived entities within the documented tolerance.
  const float bounded_power = std::min(abs_power, apparent);
  if (apparent > MIN_APPARENT_POWER_VA) {
    out.power_factor = std::copysign(bounded_power / apparent, active_power_w);
    out.power_factor_valid = std::isfinite(out.power_factor);
  }

  const float radicand = std::max(0.0f, apparent * apparent - bounded_power * bounded_power);
  out.nonactive_power_va = std::sqrt(radicand);
  out.nonactive_power_valid = std::isfinite(out.nonactive_power_va);
  return out;
}

}  // namespace esphome::bl0942::protocol
