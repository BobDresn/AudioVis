// Minimal self-contained tests for the analysis code (no framework needed).
#include "analyzer.h"
#include "ring_buffer.h"
#include "shapes.h"

#include <algorithm>
#include <cmath>
#include <complex>
#include <cstdio>
#include <vector>

static int g_failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

static const float kPi = 3.14159265358979f;

static void test_fft_sine_peaks_at_bin() {
    const int n = 256, k = 10;
    std::vector<std::complex<float>> a(n);
    for (int i = 0; i < n; ++i) a[i] = std::sin(2 * kPi * k * i / n);
    fft(a);
    int best = 0;
    for (int i = 1; i < n / 2; ++i)
        if (std::abs(a[i]) > std::abs(a[best])) best = i;
    CHECK(best == k);
    CHECK(std::abs(std::abs(a[k]) - n / 2.0f) < 1.0f);
}

static void test_ring_latest_after_wrap() {
    SampleRing ring;
    std::vector<float> data(SampleRing::kCapacity + 100);
    for (size_t i = 0; i < data.size(); ++i) data[i] = float(i);
    ring.push(data.data(), data.size());
    float out[5];
    ring.latest(out, 5);
    for (int i = 0; i < 5; ++i) CHECK(out[i] == float(data.size() - 5 + i));
}

static void test_ring_latest_before_full_pads_zero() {
    SampleRing ring;
    float in[3] = {1, 2, 3};
    ring.push(in, 3);
    float out[5];
    ring.latest(out, 5);
    CHECK(out[0] == 0 && out[1] == 0 && out[2] == 1 && out[3] == 2 && out[4] == 3);
}

static void test_analyzer_1khz_loudest_bar() {
    const float sr = 44100.f;
    Analyzer an(64);
    std::vector<float> s(an.fftSize());
    for (size_t i = 0; i < s.size(); ++i) s[i] = 0.8f * std::sin(2 * kPi * 1000.f * i / sr);
    for (int f = 0; f < 30; ++f) an.process(s.data(), sr, 1.0f / 60.0f);
    const auto& lv = an.levels();
    int best = int(std::max_element(lv.begin(), lv.end()) - lv.begin());
    float lo = an.barLowHz(best), hi = an.barHighHz(best);
    std::printf("  1kHz -> bar %d [%.0f..%.0f Hz] level %.2f\n", best, lo, hi, lv[best]);
    CHECK(lo <= 1000.f && 1000.f <= hi);
    CHECK(lv[best] > 0.5f && lv[best] <= 1.0f);
    for (float p : an.peaks()) CHECK(p >= 0.f && p <= 1.0f);
}

static void test_analyzer_silence_is_flat() {
    Analyzer an(64);
    std::vector<float> s(an.fftSize(), 0.f);
    for (int f = 0; f < 10; ++f) an.process(s.data(), 44100.f, 1.0f / 60.0f);
    for (float v : an.levels()) CHECK(v < 0.01f);
}

static bool near(float a, float b, float eps = 1e-3f) { return std::fabs(a - b) < eps; }

static void test_circle_starts_at_top_pointing_up() {
    BaseLayout L = makeLayout(BaseShape::Circle, 0, 0, 800, 600, 0.f);
    PathPoint p = basePoint(L, 0.f);
    CHECK(near(p.x, 400.f) && near(p.y, 300.f - L.radius));
    CHECK(near(p.nx, 0.f) && near(p.ny, -1.f));
    PathPoint q = basePoint(L, 0.25f);  // clockwise -> right side, normal points right
    CHECK(near(q.nx, 1.f) && near(q.ny, 0.f, 1e-3f));
    PathPoint e = basePoint(L, 1.f);    // closed loop returns to start
    CHECK(near(e.x, p.x, 0.01f) && near(e.y, p.y, 0.01f));
}

static void test_circle_breathes_with_bass() {
    float r0 = makeLayout(BaseShape::Circle, 0, 0, 800, 600, 0.f).radius;
    float r1 = makeLayout(BaseShape::Circle, 0, 0, 800, 600, 1.f).radius;
    CHECK(r1 > r0);
}

static void test_arc_is_symmetric_and_inside_area() {
    BaseLayout L = makeLayout(BaseShape::Curved, 0, 0, 1000, 600, 0.f);
    PathPoint a = basePoint(L, 0.f), b = basePoint(L, 1.f), m = basePoint(L, 0.5f);
    CHECK(near(a.y, b.y, 0.01f) && near(a.x + b.x, 1000.f, 0.01f));
    CHECK(m.y < a.y);                      // bows upward
    CHECK(near(a.x, 0.f, 0.5f) && near(b.x, 1000.f, 0.5f));  // spans edge to edge
    CHECK(a.y < 600.f);
    CHECK(near(m.nx, 0.f) && near(m.ny, -1.f));
}

static void test_flat_normal_points_up() {
    BaseLayout L = makeLayout(BaseShape::Flat, 0, 0, 1000, 600, 0.f);
    PathPoint p = basePoint(L, 0.3f);
    CHECK(near(p.nx, 0.f) && near(p.ny, -1.f));
    CHECK(near(basePoint(L, 0.f).x, 0.f) && near(basePoint(L, 1.f).x, 1000.f));
}

static void test_bands_scale_with_fullscreen_area() {
    // A 2560x1440 area offset by a top bar: the arch still spans the full width.
    BaseLayout L = makeLayout(BaseShape::Curved, 0, 60, 2560, 1300, 0.f);
    CHECK(near(basePoint(L, 0.f).x, 0.f, 0.5f) && near(basePoint(L, 1.f).x, 2560.f, 0.5f));
    CHECK(basePoint(L, 0.5f).y > 60.f && basePoint(L, 0.f).y < 1360.f);
    BaseLayout C = makeLayout(BaseShape::Circle, 0, 60, 2560, 1300, 0.f);
    CHECK(near(C.cy, 60.f + 650.f) && C.radius + C.maxDisplacement * 1.1f < 650.f);
}

static void test_spectrum_coord_mirrors_on_circle() {
    CHECK(near(spectrumCoord(BaseShape::Circle, 0.1f), spectrumCoord(BaseShape::Circle, 0.9f)));
    CHECK(near(spectrumCoord(BaseShape::Circle, 0.5f), 1.f));
    CHECK(near(spectrumCoord(BaseShape::Flat, 0.3f), 0.3f));
}

static void test_spectrum_at_hits_bar_values() {
    std::vector<float> lv = {0.1f, 0.9f, 0.4f, 0.6f, 0.2f};
    for (int i = 0; i < 5; ++i) CHECK(near(spectrumAt(lv, i / 4.f), lv[i]));
    float mid = spectrumAt(lv, 0.125f);  // between 0.1 and 0.9
    CHECK(mid > 0.1f && mid < 0.9f);
    CHECK(spectrumAt({}, 0.5f) == 0.f);
}

int main() {
    test_fft_sine_peaks_at_bin();
    test_ring_latest_after_wrap();
    test_ring_latest_before_full_pads_zero();
    test_analyzer_1khz_loudest_bar();
    test_analyzer_silence_is_flat();
    test_circle_starts_at_top_pointing_up();
    test_circle_breathes_with_bass();
    test_arc_is_symmetric_and_inside_area();
    test_flat_normal_points_up();
    test_bands_scale_with_fullscreen_area();
    test_spectrum_coord_mirrors_on_circle();
    test_spectrum_at_hits_bar_values();
    if (g_failures) {
        std::printf("%d check(s) failed\n", g_failures);
        return 1;
    }
    std::printf("All analyzer tests passed\n");
    return 0;
}
