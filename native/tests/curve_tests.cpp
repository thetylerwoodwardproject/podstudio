// The mic screen's curve maths: a few known points on each shape.
#include <cmath>
#include <cstdio>

#include "../core/curves.h"

using namespace ps::curves;
static int fails = 0, checks = 0;
#define CHECK(c, ...) do { checks++; if (!(c)) { fails++; std::printf("FAIL line %d: %s  ", __LINE__, #c); std::printf(__VA_ARGS__); std::printf("\n"); } } while (0)
static bool near(double a, double b, double eps = 1e-6) { return std::fabs(a - b) < eps; }

int main() {
    // tone: everything off is flat
    CHECK(near(tone_gain_db(1000, false, false, 50, 110, false, 50, 2800), 0.0), "flat");
    // high-pass: -3.01 dB at the corner, flat well above it, steep below it, never past -12
    CHECK(near(tone_gain_db(75, true, false, 0, 110, false, 0, 2800), -10.0 * std::log10(2.0)), "corner");
    CHECK(std::fabs(tone_gain_db(5000, true, false, 0, 110, false, 0, 2800)) < 0.001, "above the corner");
    CHECK(near(tone_gain_db(20, true, false, 0, 110, false, 0, 2800), -12.0), "clamped low");
    // Big Bottom: +8 dB at its tune frequency at full drive, half drive is half the bump, a long way off it fades out
    CHECK(near(tone_gain_db(110, false, true, 100, 110, false, 0, 2800), 8.0), "bottom peak");
    CHECK(near(tone_gain_db(110, false, true, 50, 110, false, 0, 2800), 4.0), "half drive");
    CHECK(tone_gain_db(5000, false, true, 100, 110, false, 0, 2800) < 0.01, "bottom far away");
    CHECK(near(tone_gain_db(110, false, false, 100, 110, false, 0, 2800), 0.0), "bottom off");
    // Exciter: a shelf, so at its tune frequency it is half of its full 6 dB, and it gives the full amount well above it
    CHECK(near(tone_gain_db(2800, false, false, 0, 110, true, 100, 2800), 3.0), "exciter at tune");
    CHECK(tone_gain_db(20000, false, false, 0, 110, true, 100, 2800) > 5.8, "exciter shelf");
    CHECK(tone_gain_db(100, false, false, 0, 110, true, 100, 2800) < 0.01, "exciter leaves the lows");
    // compressor
    CHECK(near(comp_out_db(-40, -22, 3, 0), -40.0), "below threshold");
    CHECK(near(comp_out_db(-22, -22, 3, 0), -22.0), "at threshold");
    CHECK(near(comp_out_db(-4, -22, 3, 0), -22.0 + 18.0 / 3.0), "above threshold");
    CHECK(near(comp_out_db(-40, -22, 3, 4.5), -35.5), "make-up gain");
    CHECK(near(comp_out_db(0, -22, 1.5, 9), 0.0), "never above 0 dB");
    // gate
    CHECK(near(gate_out_db(-50, -45, -13), -63.0), "gate closed");
    CHECK(near(gate_out_db(-45, -45, -13), -45.0), "gate open at threshold");
    CHECK(near(gate_out_db(-10, -45, -13), -10.0), "gate open");
    std::printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
