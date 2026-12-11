#include "bl0942_protocol.h"

#include <cassert>
#include <cmath>
#include <cstdint>
#include <cstdio>

using namespace esphome::bl0942::protocol;

static void put_u24(uint8_t *out, uint32_t value) {
  out[0] = static_cast<uint8_t>(value);
  out[1] = static_cast<uint8_t>(value >> 8);
  out[2] = static_cast<uint8_t>(value >> 16);
}

static void make_packet(uint8_t *packet, uint8_t address, uint32_t i_rms, uint32_t v_rms, uint32_t fast,
                        int32_t watt, uint32_t cf_cnt, uint16_t frequency, uint8_t status) {
  for (size_t i = 0; i < FULL_PACKET_SIZE; i++)
    packet[i] = 0;
  packet[0] = PACKET_HEADER;
  put_u24(packet + 1, i_rms);
  put_u24(packet + 4, v_rms);
  put_u24(packet + 7, fast);
  put_u24(packet + 10, static_cast<uint32_t>(watt));
  put_u24(packet + 13, cf_cnt);
  packet[16] = static_cast<uint8_t>(frequency);
  packet[17] = static_cast<uint8_t>(frequency >> 8);
  packet[19] = status;
  packet[22] = expected_checksum(packet, address);
}

static void close_to(float actual, float expected, float tolerance = 0.001f) {
  assert(std::fabs(actual - expected) <= tolerance);
}

int main() {
  uint8_t bytes[FULL_PACKET_SIZE]{};
  RawMeasurement raw{};

  // Complete packet, little-endian fields, signed WATT, and status low byte.
  make_packet(bytes, 0, 0x123456, 0xABCDEF, 0x00FEDC, -120, 0xFEDCBA, 20000, 0x03);
  assert(bytes[22] == 0xEA);  // fixed checksum regression vector
  assert(decode_full_packet(bytes, sizeof(bytes), 0, &raw) == DecodeError::NONE);
  assert(raw.i_rms == 0x123456);
  assert(raw.v_rms == 0xABCDEF);
  assert(raw.i_fast_rms == 0x00FEDC);
  assert(raw.watt == -120);
  assert(raw.cf_cnt == 0xFEDCBA);
  assert(raw.frequency == 20000);
  assert(raw.status == 0x03);
  assert((raw.status & STATUS_LAST_ENERGY_PULSE_REVERSE) != 0);
  assert((raw.status & STATUS_ANTI_CREEP) != 0);

  // Incorrect checksum and a checksum-valid but invalid header are distinct.
  bytes[22] ^= 0x01;
  assert(decode_full_packet(bytes, sizeof(bytes), 0, &raw) == DecodeError::CHECKSUM);
  make_packet(bytes, 0, 1, 2, 3, 4, 5, 6, 0);
  bytes[0] = 0xAA;
  bytes[22] = expected_checksum(bytes, 0);
  assert(decode_full_packet(bytes, sizeof(bytes), 0, &raw) == DecodeError::HEADER);
  assert(decode_full_packet(bytes, FULL_PACKET_SIZE - 1, 0, &raw) == DecodeError::PARTIAL);
  assert(classify_timeout(0) == ResponseTimeout::MISSING);  // no response
  assert(classify_timeout(1) == ResponseTimeout::INCOMPLETE);  // partial response

  // Signed and unsigned conversion boundaries.
  assert(sign_extend_24(0x7FFFFF) == 8388607);
  assert(sign_extend_24(0x800000) == -8388608);
  assert(sign_extend_24(0xFFFFFF) == -1);
  const uint8_t max_u24[3] = {0xFF, 0xFF, 0xFF};
  assert(read_u24_le(max_u24) == 0xFFFFFF);
  assert(sign_extend_20(0x7FFFF) == 524287);
  assert(sign_extend_20(0x80000) == -524288);
  assert(sign_extend_20(0xFFFFF) == -1);

  assert(std::isnan(frequency_hz(0)));
  close_to(frequency_hz(20000), 50.0f);

  // A zero denominator is explicitly invalid for PF; zero load still has 0 VA nonactive power.
  auto zero_load = derive(120.0f, 0.0f, 0.0f, 0, 0, false);
  assert(zero_load.apparent_power_valid && zero_load.apparent_power_va == 0.0f);
  assert(!zero_load.power_factor_valid);
  assert(zero_load.nonactive_power_valid && zero_load.nonactive_power_va == 0.0f);

  auto near_zero = derive(120.0f, 0.0005f, 0.0f, 1, 1, false);
  assert(near_zero.apparent_power_valid && !near_zero.power_factor_valid);
  assert(!near_zero.fast_current_ratio_valid);
  auto invalid_voltage = derive(NAN, 2.0f, 0.0f, 1000, 363, false);
  assert(!invalid_voltage.apparent_power_valid && !invalid_voltage.power_factor_valid);
  auto invalid_power = derive(120.0f, 2.0f, NAN, 1000, 363, false);
  assert(invalid_power.apparent_power_valid && !invalid_power.power_factor_valid);
  assert(!invalid_power.nonactive_power_valid);

  // Requested regression vectors: positive, partial, and reverse active power.
  auto unity = derive(120.0f, 2.0f, 240.0f, 1000, 363, false);
  assert(unity.power_factor_valid && unity.nonactive_power_valid);
  close_to(unity.power_factor, 1.0f);
  close_to(unity.nonactive_power_va, 0.0f);
  auto half = derive(120.0f, 2.0f, 120.0f, 1000, 363, false);
  assert(half.power_factor_valid && half.nonactive_power_valid);
  close_to(half.power_factor, 0.5f);
  close_to(half.nonactive_power_va, 207.846f, 0.002f);
  auto reverse = derive(120.0f, 2.0f, -120.0f, 1000, 363, false);
  assert(reverse.power_factor_valid && reverse.nonactive_power_valid);
  close_to(reverse.power_factor, -0.5f);
  close_to(reverse.nonactive_power_va, 207.846f, 0.002f);
  close_to(half.fast_current_ratio, 0.363f);

  // 300 W at 240 VA exceeds max(1 VA, 2% of S); derived PF/N become invalid.
  auto impossible = derive(120.0f, 2.0f, 300.0f, 1000, 363, false);
  assert(impossible.apparent_power_valid);
  assert(impossible.inconsistent && impossible.grossly_inconsistent);
  assert(!impossible.power_factor_valid && !impossible.nonactive_power_valid);

  // Small overshoot is visible diagnostically but bounded for user-facing sensors.
  auto within_tolerance = derive(120.0f, 2.0f, 242.0f, 1000, 363, false);
  assert(within_tolerance.inconsistent && !within_tolerance.grossly_inconsistent);
  assert(within_tolerance.power_factor_valid && within_tolerance.nonactive_power_valid);
  close_to(within_tolerance.power_factor, 1.0f);
  close_to(within_tolerance.nonactive_power_va, 0.0f);

  // Anti-creep means the IC has suppressed WATT and I_RMS: do not synthesize derived zeroes.
  auto anti_creep = derive(120.0f, 0.0f, 0.0f, 0, 0, true);
  assert(!anti_creep.apparent_power_valid && !anti_creep.power_factor_valid);
  assert(!anti_creep.nonactive_power_valid && !anti_creep.fast_current_ratio_valid);

  assert(!is_stale(1100, 1000, 100));
  assert(is_stale(1101, 1000, 100));
  assert(is_stale(50, 0xFFFFFFF0u, 50));  // unsigned uptime wrap is handled

  std::puts("BL0942 protocol/math tests: PASS");
  return 0;
}
