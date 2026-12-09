# Third-party code and assets

| component | version | licence | where |
|---|---|---|---|
| JUCE | 9.0.4 | AGPLv3, or a commercial JUCE licence | `external/JUCE` (git submodule) |
| doctest | 2.4.11 | MIT | `external/doctest` (tests only) |
| pocketfft (C++ header) | commit in `external/pocketfft/COMMIT` | BSD-3-Clause | `external/pocketfft` |
| pffft (Julien Pommier, from FFTPACK) | commit in `external/pffft/COMMIT` | FFTPACK licence (BSD-style), `external/pffft/LICENSE.txt` | `external/pffft` |
| nlohmann/json | 3.11.3 | MIT | `external/nlohmann` |
| Source Sans 3 | 3.052 | SIL Open Font License 1.1 | `assets/fonts` (embedded in the binary) |
| Example room audio | | CC BY 4.0 | `assets/examples` (embedded; credits in `assets/examples/CREDITS.md`) |
| Audition voice (CSTR VCTK Corpus 0.92, speaker p225) | 0.92 | CC BY 4.0 | `assets/audition` (embedded; credits in `assets/audition/CREDITS.md`) |
| ONNX Runtime | 1.31.0 | MIT | downloaded and hash-checked by `cmake/OnnxRuntime.cmake` (not in the repo); its library ships inside the plugin |

Added as the work proceeds: r8brain-free-src (MIT), and more demo audio, credited next to it.
The test audio in `models/*/golden/` and `tests/golden/` is credited in the `CREDITS.md` next to it.

**JUCE:** this project uses JUCE under the AGPLv3, so anyone who receives a binary must also be able to get the
source. Distributing a closed-source build would need a commercial JUCE licence.

**Network weights** (added later under `models/`) have their own non-commercial licence: some of the data they were
trained on is licensed for non-commercial use only.
