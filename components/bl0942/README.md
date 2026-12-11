# BL0942 local component

This component is based on the ESPHome BL0942 implementation from release
`2026.8.2`, tag commit
[`8b5c06add684cdbef0613e1c295c0f4e6f9dc5c2`](https://github.com/esphome/esphome/tree/2026.8.2/esphome/components/bl0942).
The component files were copied from the build environment
`automatous-io/shelly-gen4-esphome-builder:2026.8.2@sha256:e155a604e5efcd186052e4254a989c4e278bb79ce9b4aaf094de0a1f95df95a5`,
based on `ghcr.io/esphome/esphome:2026.8.2` pinned in `.devcontainer/Dockerfile`,
before the additive Phase 1 changes.

The upstream ESPHome project is licensed under MIT; its license is included in
this directory. Preserve that license and upstream attribution in derived
copies and contributions.

Local builds use this component through the generated wrapper in
`scripts/build.py`, together with this checkout's `shelly_gen4_partition`
component. The `external_components` URL in `configs/shelly-gen4-base.yaml`
remains for standalone/adopted-device configuration imports; the local build
wrapper selects the checkout's components instead.

## Phase 1 behavior

- Existing sensors, their publication order, interval, calibration references,
  register writes, and protection callbacks are unchanged.
- Optional snapshot-derived sensors are populated only from a complete packet
  that passes both checksum and header validation.
- Derived `S`, PF, nonactive power, and experimental fast-current ratio become
  invalid after `max(30 seconds, 3 × update_interval)` without a valid packet.
  They are invalidated with `NaN`, not zero. Existing sensors retain their
  prior behavior.
- Anti-creep status invalidates derived electrical quantities because the IC
  can suppress both `WATT` and `I_RMS` in that state.
- A measurement inconsistency is recorded whenever `abs(P) > S`. User-facing
  PF/nonactive values are invalid when the excess exceeds
  `max(1 VA, 2% of S)`; smaller excesses are bounded to the physical interval
  but remain visible in the inconsistency counter.
- PF is signed `P/S`, dimensionless, and unavailable for `S <= 0.1 VA`.
  Nonactive power is `sqrt(max(S² − P², 0))` in VA; it is not labeled reactive
  power. Fast-current ratio is experimental and unavailable below 0.1 A RMS.
  The datasheet's approximate ratio of 0.363 is not treated as a waveform-
  independent calibration constant.
- Status decoding is limited to bit 0 (direction of the last energy pulse) and
  bit 1 (active-power anti-creep). It does not infer instantaneous direction
  or assign meanings to reserved bits.
- Diagnostic counters are unsigned 32-bit values and wrap modulo 2³². ESPHome
  sensor entities carry float32 values, so integer increments cease to be
  exactly representable above 2²⁴. The raw BL0942 measurement registers are at
  most 24 bits and remain exactly representable as float32.
- The 60-second packet-rate window measures valid host-received packets, not
  the BL0942's internal ADC/RMS update rate. The acquisition timestamp is
  monotonic uptime milliseconds and wraps modulo 2³².
- Discarded-byte diagnostics count bytes explicitly drained by this component
  after partial timeouts or complete invalid frames. They cannot account for
  UART-driver hardware overruns that the ESPHome UART API does not expose.

The snapshot groups values from one validated UART response for derived
calculation; it does not prove that the IC used simultaneous internal ADC or
integration windows for every field.
