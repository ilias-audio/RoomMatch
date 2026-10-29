# Engine golden data

Written by FDN2FDN `scripts/plugin/make_golden.py` from a float64 reference of the reverb's closed form. Each folder holds `case.json` (parameters in the plugin's units, delays, tolerances, array index) and little-endian binary arrays. The IR is circular (192000 samples, 4 s): fold the engine's impulse response modulo 192000 before comparing.
