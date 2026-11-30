// The shapes drawn on the advanced mic screen. They are display-only sketches made from the settings, not measurements:
// the PodMic doesn't report how much it is compressing or gating, so nothing here comes from the mic itself.
#pragma once
#include <algorithm>
#include <cmath>

namespace ps::curves {

constexpr double kHpfHz = 75.0;                           // the mic's high-pass corner
constexpr double kMinDb = -60.0, kToneRangeDb = 12.0;

// Combined gain of the high-pass filter, Big Bottom (a bump at its tune frequency) and the Aural Exciter (a high shelf from
// its tune frequency up), in dB, limited to +-12.
inline double tone_gain_db(double hz, bool hpf, bool bottom_on, double drive_pct, double bottom_hz, bool exciter_on,
                           double harmonics_pct, double exciter_hz) {
    double g = 0;
    if (hpf) g += -10.0 * std::log10(1.0 + std::pow(kHpfHz / hz, 4.0));
    if (bottom_on) { const double o = std::log2(hz / bottom_hz); g += drive_pct / 100.0 * 8.0 * std::exp(-o * o / 0.9); }
    if (exciter_on) g += harmonics_pct / 100.0 * 6.0 / (1.0 + std::pow(exciter_hz / hz, 2.0));
    return std::max(-kToneRangeDb, std::min(kToneRangeDb, g));
}

// Compressor input/output: unity below the threshold, 1/ratio above it, then make-up gain, never above 0 dB.
inline double comp_out_db(double in_db, double threshold_db, double ratio, double makeup_db) {
    const double o = in_db <= threshold_db ? in_db : threshold_db + (in_db - threshold_db) / ratio;
    return std::min(0.0, o + makeup_db);
}

// Gate input/output: below the threshold the signal is turned down by `range_db` (a negative number).
inline double gate_out_db(double in_db, double threshold_db, double range_db) {
    return in_db < threshold_db ? in_db + range_db : in_db;
}

}  // namespace ps::curves
