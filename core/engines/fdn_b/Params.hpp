#pragma once

#include <array>
#include <numbers>

namespace roommatch::fdnb
{
inline constexpr int kLines = 8;
inline constexpr int kBands = 9;       // decay bands, 62.5 Hz .. 16 kHz
inline constexpr int kSections = 11;   // low shelf, 9 peaks, high shelf
inline constexpr int kThird = 31;      // third-octave EQ knots, 24.8 Hz .. 25.4 kHz
inline constexpr double kFs = 48000.0; // the engine is defined at 48 kHz
inline constexpr int kIrLength = 192000;

// What the engine realises, for the model's knobs after the engineer's controls: Size covers the Size control
// (x0.5..x2) on the network's 0.67..1.49; decay times cover the Decay control (x0.25..x4) on 0.10..3.96 s, up to a
// near-lossless 20 s.
inline constexpr double kMinSize = 0.33, kMaxSize = 3.0;
inline constexpr double kMinRt60 = 0.05, kMaxRt60 = 20.0;
// Each delay line's length in samples at 48 kHz, whatever Size and the per-line delay controls ask: at most 0.5 s
// (the real-time lines hold 32768 samples), at least 32 samples.
inline constexpr double kMinDelaySamples = 32.0, kMaxDelaySamples = 24000.0;

/** Every knob of the reverb, in the units of the model bundle's outputs (gains calibrated so a matched
    IR has about unit energy). Defaults are the network's neutral settings. */
struct Params
{
    std::array<double, kLines> inGains {};           // unit-norm
    std::array<double, kLines> outGains {};          // |c| is the late level
    std::array<double, kBands> rt60 {};              // seconds
    std::array<double, kSections> toneDb {};         // tone EQ commands (early + late)
    double direct = 0.0;                             // direct gain
    double size = 1.0;                               // x the delay lengths
    std::array<double, kLines> lineScale { 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0, 1.0 };   // x each line's length, on top
                                                     // of Size (not a model output: the engineer's per-line control)
    std::array<double, 3> diffusion { std::numbers::pi / 4, std::numbers::pi / 4, std::numbers::pi / 4 };
    double predelay = 0.0;                           // samples at 48 kHz; moves the whole response
    double directDamping = 0.0;                      // one-pole coefficient
    std::array<double, kThird> directEqDb {};
    double erOnsetMs = 3.42;                         // early reflections, after the direct sound
    double erLevelDb = -10.0;                        // re the direct gain squared
    double erDecayMs = 30.0;                         // 60 dB envelope decay
    double roomVolumeM3 = 200.0;                     // sets the echo density growth
    double erDamping = 0.113;                        // one-pole coefficient
    std::array<double, kThird> eq3Db {};             // output EQ (everything)
    double edgeHz = 23000.0;                         // recording band limit; >= 20 kHz means none
};

/** How the engine realises the parameters (not part of the model). */
struct Options
{
    bool roundDelays = true;       // delay lengths at whole samples (the model's are fractional when Size != 1)
    bool shelfGuard = true;        // keep the decay filters' shelves from leaving DC or Nyquist undamped
    double shelfGuardRatio = 3.0;  // DC / Nyquist may ring at most this many times longer than the edge band
};
} // namespace roommatch::fdnb
