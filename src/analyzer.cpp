#include "analyzer.h"

#include <algorithm>
#include <cmath>

namespace {
constexpr float kPi = 3.14159265358979f;
constexpr float kMinHz = 30.f;
constexpr float kMaxHz = 16000.f;
constexpr float kFloorDb = -70.f;     // maps to bar height 0
constexpr float kTiltDbPerOct = 3.f;  // lift highs a bit; music spectra fall off
constexpr float kAttack = 35.f;       // how fast bars rise (1/s)
constexpr float kRelease = 7.f;       // how fast bars fall (1/s)
constexpr float kPeakHold = 0.35f;    // seconds a peak cap waits before falling
constexpr float kPeakFall = 0.9f;     // peak cap fall speed (height/s)
}  // namespace

void fft(std::vector<std::complex<float>>& a) {
    const size_t n = a.size();
    // Bit-reversal permutation.
    for (size_t i = 1, j = 0; i < n; ++i) {
        size_t bit = n >> 1;
        for (; j & bit; bit >>= 1) j ^= bit;
        j ^= bit;
        if (i < j) std::swap(a[i], a[j]);
    }
    // Butterflies.
    for (size_t len = 2; len <= n; len <<= 1) {
        float ang = -2.f * kPi / float(len);
        std::complex<float> wlen(std::cos(ang), std::sin(ang));
        for (size_t i = 0; i < n; i += len) {
            std::complex<float> w(1.f, 0.f);
            for (size_t k = 0; k < len / 2; ++k) {
                std::complex<float> u = a[i + k];
                std::complex<float> v = a[i + k + len / 2] * w;
                a[i + k] = u + v;
                a[i + k + len / 2] = u - v;
                w *= wlen;
            }
        }
    }
}

Analyzer::Analyzer(int bars, int fftSize)
    : fftSize_(fftSize),
      window_(fftSize),
      buf_(fftSize),
      edges_(bars + 1),
      target_(bars, 0.f),
      levels_(bars, 0.f),
      peaks_(bars, 0.f),
      peakHold_(bars, 0.f) {
    for (int i = 0; i < fftSize; ++i)
        window_[i] = 0.5f * (1.f - std::cos(2.f * kPi * i / float(fftSize - 1)));
    computeEdges(44100.f);
}

void Analyzer::computeEdges(float sampleRate) {
    sampleRate_ = sampleRate;
    const int bars = int(levels_.size());
    const float hi = std::min(kMaxHz, sampleRate * 0.5f);
    for (int i = 0; i <= bars; ++i)
        edges_[i] = kMinHz * std::pow(hi / kMinHz, float(i) / float(bars));
}

void Analyzer::process(const float* samples, float sampleRate, float dt) {
    if (sampleRate != sampleRate_) computeEdges(sampleRate);

    for (int i = 0; i < fftSize_; ++i) buf_[i] = samples[i] * window_[i];
    fft(buf_);

    // |X| * 2 / sum(window) gives the amplitude of a sinusoid; Hann sum = N/2.
    const float norm = 4.f / float(fftSize_);
    const float binHz = sampleRate / float(fftSize_);
    const int maxBin = fftSize_ / 2 - 1;
    auto mag = [&](float bin) {
        // Linear interpolation so narrow low-frequency bars still get a value.
        bin = std::clamp(bin, 0.f, float(maxBin));
        int b0 = int(bin);
        int b1 = std::min(b0 + 1, maxBin);
        float t = bin - float(b0);
        return (std::abs(buf_[b0]) * (1.f - t) + std::abs(buf_[b1]) * t) * norm;
    };

    const int bars = int(levels_.size());
    for (int b = 0; b < bars; ++b) {
        float lo = edges_[b] / binHz, hi = edges_[b + 1] / binHz;
        float amp = mag(std::sqrt(lo * hi));  // geometric centre
        for (int k = int(std::ceil(lo)); k <= int(hi) && k <= maxBin; ++k)
            amp = std::max(amp, std::abs(buf_[k]) * norm);

        float centreHz = std::sqrt(edges_[b] * edges_[b + 1]);
        float db = 20.f * std::log10(amp + 1e-9f) +
                   kTiltDbPerOct * std::log2(centreHz / 1000.f);
        target_[b] = std::clamp((db - kFloorDb) / -kFloorDb, 0.f, 1.f);
    }
    smoothToward(target_, dt);
}

void Analyzer::decay(float dt) {
    std::fill(target_.begin(), target_.end(), 0.f);
    smoothToward(target_, dt);
}

void Analyzer::smoothToward(const std::vector<float>& target, float dt) {
    const float up = 1.f - std::exp(-kAttack * dt);
    const float down = 1.f - std::exp(-kRelease * dt);
    for (size_t b = 0; b < levels_.size(); ++b) {
        float& lv = levels_[b];
        lv += (target[b] - lv) * (target[b] > lv ? up : down);

        if (lv >= peaks_[b]) {
            peaks_[b] = lv;
            peakHold_[b] = kPeakHold;
        } else if (peakHold_[b] > 0.f) {
            peakHold_[b] -= dt;
        } else {
            peaks_[b] = std::max(lv, peaks_[b] - kPeakFall * dt);
        }
    }
}
