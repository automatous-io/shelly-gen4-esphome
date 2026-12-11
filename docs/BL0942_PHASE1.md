# BL0942 passive instrumentation — Phase 1

## Reproducibility and source provenance

- ESPHome baseline: `2026.8.2`, tag commit
  `8b5c06add684cdbef0613e1c295c0f4e6f9dc5c2`.
- The base component source is in `components/bl0942/`; its ESPHome MIT
  license and source attribution are preserved in that directory.
- The builder image is pinned by digest in `.devcontainer/Dockerfile`.
- The pre-Phase-1 repository and partition component baseline is commit
  `6e5829527bda987f9893a5fec8e541f9719a7a27`. The partition component remains
  the tracked checkout version under `components/shelly_gen4_partition/`
  (introduced in commit `f563236debfa0784b512c3290e2a8e542d34b140`); the
  partition CSV/layout is unchanged.
- The devcontainer base image is
  `ghcr.io/esphome/esphome:2026.8.2@sha256:000c5ee5ee96d57208ee48f2d255f73713236f183959803e64cd0b00c39b277b`.
- The builder used for the recorded local firmware is
  `automatous-io/shelly-gen4-esphome-builder:2026.8.2@sha256:e155a604e5efcd186052e4254a989c4e278bb79ce9b4aaf094de0a1f95df95a5`
  (Python 3.14.6, ESPHome 2026.8.2, ESP-IDF 5.5.5).
- `scripts/build.py` supplies the local `components/` path for local builds.
  The remote component reference in the base YAML is retained for adopted
  devices that import the configuration without cloning this repository.
- No new services, cloud dependencies, packages, register reads, or register
  writes were added.

Build and run the portable tests with:

```bash
tests/run_bl0942_protocol_tests.sh
python3 scripts/build.py shelly-plug-us-gen4
```

The container version and dependency pin must match the repository baseline;
the optional schema is intentionally additive so configurations that omit the
new fields retain the prior behavior.

## Snapshot and Home Assistant entities

The Plug US Gen4 configuration enables these additional entities. The five
existing entities and IDs remain unchanged.

| Entity | ID | Unit / semantics |
|---|---|---|
| Apparent Power | `sensor_apparent_power` | VA; `V × I` from one validated packet |
| Power Factor | `sensor_power_factor` | Signed, dimensionless `P/S`; not percent |
| Nonactive Power | `sensor_nonactive_power` | VA; `sqrt(max(S² − P², 0))`; not reactive power |
| Raw Fast Current | `sensor_raw_fast_current` | Counts; no calibrated ampere value in this phase |
| Raw RMS Current | `sensor_raw_rms_current` | Counts |
| Raw RMS Voltage | `sensor_raw_rms_voltage` | Counts |
| Raw Active Power | `sensor_raw_active_power` | Signed counts |
| Raw Energy Counter | `sensor_raw_energy_counter` | 24-bit counts |
| Raw Frequency Register | `sensor_raw_frequency` | Counts; zero is invalid for frequency conversion |
| Raw Status Byte | `sensor_raw_status_byte` | Low eight bits only |
| Fast Current Ratio (Experimental) | `sensor_fast_current_ratio` | `I_FAST_RMS/I_RMS`; unavailable below 0.1 A RMS |
| BL0942 Requests | `sensor_bl0942_requests` | Request counter |
| BL0942 Valid Packets | `sensor_bl0942_valid_packets` | Checksum- and header-valid packets |
| BL0942 Checksum Failures | `sensor_bl0942_checksum_failures` | Complete frames rejected by checksum |
| BL0942 Invalid Headers | `sensor_bl0942_invalid_headers` | Checksum-valid frames with an invalid header |
| BL0942 Partial Timeouts | `sensor_bl0942_partial_timeouts` | Incomplete responses discarded after timeout |
| BL0942 Missing Response Timeouts | `sensor_bl0942_missing_timeouts` | Requests with no response bytes before timeout |
| BL0942 Discarded RX Bytes | `sensor_bl0942_discarded_rx_bytes` | Bytes explicitly drained from incomplete/invalid frames |
| BL0942 Measurement Inconsistencies | `sensor_bl0942_inconsistencies` | `abs(P) > S`, including tolerated small excesses |
| BL0942 Time Since Valid Measurement | `sensor_bl0942_last_valid_age` | Seconds; continues increasing without responses |
| BL0942 Valid Packet Rate | `sensor_bl0942_valid_packet_rate` | Packets/s over a 60-second window |
| BL0942 Measurement Valid | `binary_sensor_bl0942_measurement_valid` | False until first valid packet and after stale timeout |
| BL0942 Last Energy Pulse Reverse | `binary_sensor_bl0942_last_energy_pulse_reverse` | Status bit 0; direction of the last energy pulse only |
| BL0942 Active Power Anti-creep | `binary_sensor_bl0942_anti_creep` | Status bit 1 |

The internal typed snapshot includes uptime-millisecond acquisition time,
sequence number, the raw packet registers, the existing calibrated values,
the decoded low status byte, and all derived values. It is built only after
checksum and header validation. It provides packet-level coherence for host
calculation, **not** a claim that BL0942 internal ADC/integration windows are
simultaneous.

## Validity and diagnostics behavior

- Stale timeout is `max(30 s, 3 × configured update interval)`; with the Plug
  US Gen4's 10-second interval it is 30 seconds.
- Invalid packets do not replace the latest valid snapshot. New derived
  electrical entities are published as invalid (`NaN`) once the last valid
  packet is stale. No zero is synthesized on communication failure. Existing
  voltage/current/power/energy/frequency entities and their callbacks keep
  their original publication behavior.
- `S`, PF, nonactive power, and fast-current ratio are invalid while status bit
  1 indicates anti-creep because the IC may suppress both `WATT` and `I_RMS`.
- The allowed apparent-power tolerance is `max(1 VA, 2% × S)`. Any
  `abs(P) > S` increments the inconsistency counter. If the excess is within
  tolerance, published PF/N are bounded; beyond it, PF/N are invalid. The
  counter preserves visibility of even the bounded inconsistency.
- Missing-response and partial-response timeouts are separate. The byte counter
  counts bytes actually drained after partial timeout and complete invalid
  frames. UART hardware overrun counts are not available through this API.
- Communication counters and sequence are `uint32_t`, wrapping modulo 2³².
  ESPHome sensor states are float32: all 24-bit raw register values fit exactly,
  but diagnostic counter increments above 2²⁴ may not. The last-valid timestamp
  is monotonic uptime and wraps modulo 2³².
- Polling remains 9600 baud at the existing 10-second cadence. No new
  transaction is made. The existing software protection only evaluates new
  readings when valid meter packets arrive; loss of packets can prevent it from
  evaluating new voltage/current/power readings. No communication-loss relay
  policy is introduced here.
- The full 10-bit STATUS register is not read in Phase 1. Only documented low
  bits 0 and 1 are decoded; bits 2–7 remain reserved/opaque, and bits 8–9 are
  not inferred from the packet.

## Automated validation and build results

- `tests/run_bl0942_protocol_tests.sh`: **PASS** (packet fixtures/checksum,
  partial and absent responses, 20-/24-bit boundaries, stale timing, status,
  derived math, and requested numerical vectors).
- `python3 tests/test_build_staging.py`: **PASS** (local staged config removes
  the original Automatous component source).
- `python3 tests/test_upload_script.py`: **PASS** (native OTA transport
  selection, local wrapper, raw-app checks, and no-write dry run).
- `python3 -m py_compile scripts/build.py scripts/upload.py
  components/bl0942/sensor.py tests/test_upload_script.py` and `git diff
  --check`: **PASS**.
- All four BL0942 configurations compile with ESPHome 2026.8.2. The local Plug
  build copied `components/bl0942/bl0942.cpp` byte-for-byte into generated
  source and generated `set_apparent_power_sensor` calls. Final build logs
  contain no clone/fetch of the original Automatous repository.

| Configuration | Raw app image | App slot | Free after build |
|---|---:|---:|---:|
| Plug US Gen4 | 1,676,368 B | 3,145,728 B | 1,469,360 B (46.71%) |
| EM Mini Gen4 | 1,634,640 B | 3,080,192 B | 1,445,552 B (46.93%) |
| 1PM Mini Gen4 | 1,624,464 B | 3,145,728 B | 1,521,264 B (48.36%) |
| 1PM Gen4 | 1,623,712 B | 3,145,728 B | 1,522,016 B (48.38%) |

The Plug US Gen4 Phase 0 baseline was 1,670,832 B. Phase 1 is **+5,536 B**
(about 0.33%); it uses 53.29% of the app slot. Partition files and GPIOs are
unchanged. Each final local build log is at
`/tmp/shelly-phase1-final-<model>.log`. Raw apps, OTA ZIPs, and full-flash UART
images are under `configs/.esphome/build/<model>/build/` and the repository
root, respectively. Their checksums are recorded in
[`BL0942_PHASE1_SHA256SUMS`](BL0942_PHASE1_SHA256SUMS) and verify with
`sha256sum -c docs/BL0942_PHASE1_SHA256SUMS`.

The Phase 1 raw application image was uploaded to two physical Plug US Gen4
devices by OTA; no full-flash UART image was used. No release was published or
pushed.

## Hardware validation checklist

Two Plug US Gen4 devices now have Phase 1 hardware smoke tests recorded below.
These establish that the firmware boots and the metering UART produces valid
data; they are not calibrated metrology or protection acceptance tests. Before
relying on the new entities:

1. Back up the device and confirm the same stock-compatible partition layout
   and inactive-slot OTA procedure; do not flash the Phase 1 UART image as part
   of this validation.
2. With a suitably isolated, current-limited bench setup, compare voltage,
   current, and active power against a calibrated reference instrument using a
   known resistive load. Verify existing calibration and trip thresholds remain
   unchanged.
3. Repeat a low-load/no-load condition under controlled bench conditions.
   Unit B has one field observation of anti-creep bit 1; confirm the derived
   values become invalid rather than asserting measured zero power/current.
4. Test import/reverse flow only with an appropriate safe setup. Confirm bit 0
   tracks the last CF pulse direction and is not treated as instantaneous
   direction.
5. Observe requests, valid packets, counters, age, rate, and validity during
   normal operation. Disconnect/reconnect the meter only in a safe lab setup;
   age must continue increasing, derived entities must become invalid after the
   timeout, and recovery must restore validity on the next valid packet.
6. Confirm the existing two-consecutive-sample overvoltage, overcurrent, and
   overpower callbacks still trip as before. With 10-second acquisition, the
   existing measurements can require two sample observations; this latency is
   not changed by Phase 1.
7. Check behavior around a controller restart and complete power interruption.
   The current default startup behavior requests a BL0942 soft reset; persistent
   energy behavior is intentionally not implemented in this phase.
8. Do not infer waveform quality, THD, phase displacement, reactive power, or
   calibrated fast-current amperes from these entities. Such claims require
   separate reference measurements and the later waveform phase.

## Hardware smoke-test observations

The following observations were collected in December 2026. Device IPs and
identifiers are intentionally omitted.

### Unit A — stock firmware converted with the OTA ZIP

- The stock Shelly UI accepted the project OTA ZIP. After reboot, the local
  ESPHome UI exposed the expanded Phase 1 entity set.
- At one snapshot the BL0942 reported 39 requests and 39 valid packets, a
  0.100 Hz request rate, and a 6.0 s last-valid age. Checksum failures,
  invalid headers, discarded RX bytes, timeouts, and measurement
  inconsistencies were all zero.
- The same snapshot showed 117.1 V, 0.10 A, 2.4 W, 11.17 VA apparent power,
  0.216 power factor, and 10.908 VA nonactive power. No traceable reference
  instrument or documented known load was used for this snapshot; it is a
  communications/data-plausibility observation, not an accuracy result.

### Unit B — already running the previous ESPHome app

- A raw-app upload through the browser `/update` form did not leave Phase 1
  active: a fresh browser context still showed the old entity set. The browser
  response itself was not captured, so the exact failure mode is unknown.
- The same verified 1,676,368-byte raw app was then sent using native ESPHome
  OTA v2. The CLI completed the handshake, reported a 6.37 s upload and
  `OTA successful`, and the device went offline and returned. A cache-bypassing
  page load then showed the Phase 1 entity set.
- After reboot, measurement validity was ON, with 10 requests and 10 valid
  packets, a 3.4 s last-valid age, and zero observed checksum/header/timeout/
  discarded-byte/inconsistency errors. The device showed 116.2 V, 0.00 A, and
  0.0 W. Raw status `0x22` had the documented anti-creep bit set; the derived
  apparent/nonactive power and power-factor sensors correctly showed `NA`.
- Before the update the UI showed the relay ON and no measured load. No relay
  command was issued during the OTA test. No deliberate trip, calibrated-load,
  long-duration, or persistence test was performed.

See [Firmware Updates](FW_UPDATE.md) for the tested distinction between stock
conversion and app-only native OTA. The ESPHome web-server OTA handler can
reboot quickly after success, so a browser connection error alone does not
diagnose the upload outcome.

## Phase 2 readiness

**Decision: GO to begin Phase 2 implementation; not yet a GO to claim Phase 1
metrology or protection behavior fully validated.**

The original Phase 2 scope is acquisition/publication separation: independently
configurable request and publication intervals, a nonblocking one-request-at-a-
time UART transaction, preservation of checksum/timeout/resynchronization and
watchdog behavior, no assumption that faster polling accelerates the IC's
internal register refresh, preservation of protection timing, and optional
local min/max/average/standard-deviation/excursion statistics.

The Phase 1 baseline is sufficient to start that work: host protocol tests and
all four target builds pass; the current loop is nonblocking and guards one
outstanding request; and both hardware smoke tests delivered fresh valid
packets without observed communication errors. The native app-only OTA path
also succeeded on an already-converted device.

The main Phase 2 gaps are real and should shape the implementation:

- The Plug still uses one 10 s polling interval to trigger requests; publication
  occurs on valid responses. Independent acquisition and publication intervals
  are not implemented.
- The optional local statistics are not implemented.
- No calibrated reference/load matrix, measured trip-timing baseline, deliberate
  protection trip, long-duration run, or restart/power-loss persistence test has
  been completed. Phase 2 must not claim these as validated.

Before changing intervals, record the current measurement cadence and existing
protection response on a suitably isolated, current-limited bench setup. Phase
2 acceptance should then include scheduler/state-machine tests for concurrent
and stale responses, watchdog compatibility, backward-compatible defaults, and
hardware confirmation that the existing protections retain their timing. The
observed 0.100 Hz request/valid-packet cadence on Unit A matched the configured
10 s request interval; it is not proof of the BL0942's internal
measurement-refresh rate.
