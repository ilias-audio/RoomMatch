# Third-party code and assets

| component | version | licence | where |
|---|---|---|---|
| JUCE | 9.0.4 | AGPLv3, or a commercial JUCE licence | `external/JUCE` (git submodule) |
| doctest | 2.4.11 | MIT | `external/doctest` (tests only) |

Added as the work proceeds: ONNX Runtime (MIT), pocketfft (BSD-3-Clause), nlohmann/json (MIT),
r8brain-free-src (MIT), Source Sans 3 (SIL Open Font License), and the demo audio with its credits in
`assets/CREDITS.md`.

**JUCE:** this project uses JUCE under the AGPLv3, so anyone who receives a binary must also be able to get the
source. Distributing a closed-source build would need a commercial JUCE licence.

**Network weights** (added later under `models/`) have their own non-commercial licence: some of the data they were
trained on is licensed for non-commercial use only.
