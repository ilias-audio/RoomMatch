# Analysis golden data

Written by FDN2FDN `scripts/plugin/make_golden_analysis.py`. Each folder is one impulse response at 48 kHz:
`case.json` (the input, the Python outputs and an index of binary arrays) and little-endian arrays.

- **Inputs.** Measured rooms are stored up to their last non-zero sample (`input.f32`); zero-pad them to
  `input.length`. Renders are the engine golden IRs (`tests/golden/engine/<engine_case>/ir.f32`) times
  `input.scale` (the bundle's iso_scale: the analyser's thresholds are absolute, so it runs at the training
  energy). The synthetic response is stored whole.
- **ISO analysis** (`iso`): rirdb's analyser (pyrato 1.1.0, pyfar 0.8.1), per band 63 Hz .. 8 kHz and broadband
  (`bb`), with debugging values (initial noise, the "still decaying" test, the T30 regression line).
  `edc_bands_db` holds every band's decay every 10 ms, `curve_bb_db` the broadband one every 1 ms.
- **Graph data**: `schroeder_bb_db` (plain Schroeder decay, not for measured rooms), `relief_db_sub` (energy
  decay relief, every 16th bin and 4th frame; references masked at their octave intersections), `power_*`
  (1/24-octave response), `colour` (third-octave levels in colour_err's windows), `envelope` (1 ms frames
  over 100 ms, dB re the reference room's loudest frame), `numbers`.
- **Fine-tune measurements**: `schroeder_t30` (the research function in float32, and float64), and
  `pairs.json` (late_tone_correction on target / render pairs).

Non-finite numbers are written as the strings "nan", "inf", "-inf".
