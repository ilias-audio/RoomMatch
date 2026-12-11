# Credits for the built-in examples

- `meeting-room`: the Mermaid meeting room from the OK5 dataset, Aalto Acoustics Lab (CC BY 4.0,
  doi:10.5281/zenodo.18622201); one channel, trimmed at its onset to 4 s, level-scaled. The knobs are the
  network's match of it and the Fine-tune's correction of that match.
- `office`, `theatre`, `studio`, `concert-hall`, `cathedral`: one channel of each measured impulse response, trimmed
  at its onset to 4 s and scaled to unit energy, matched the same way (network, then Fine-tune) with
  `tools/match_check --examples`. Mid-band T30 (500 Hz to 1 kHz) of the measurement: 0.67, 0.84, 0.9, 1.85 and
  6.2 s; the cathedral rings longer than the reverb can (about 4 s), so its match decays sooner.
  - `office`: BUT Speech@FIT Reverb Database, office L207 (CC BY 4.0).
  - `theatre`: OpenAIR library, University of York, Theatre 41 (CC BY 4.0).
  - `studio`: RSoANU RIR dataset, Australian National University, recording studio (CC BY 4.0).
  - `concert-hall`: OpenAIR library, University of York, Jack Lyons Concert Hall (public domain).
  - `cathedral`: OpenAIR library, University of York, St Paul's Cathedral (CC BY 4.0).
  The licences are those recorded in the project's dataset registry; none of these rooms was in the network's
  training data.
