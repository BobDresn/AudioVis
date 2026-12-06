#pragma once
#include <complex>
#include <vector>

// In-place iterative radix-2 FFT. a.size() must be a power of two.
void fft(std::vector<std::complex<float>>& a);

// Turns a window of audio samples into smoothed, log-spaced spectrum bars.
class Analyzer {
public:
    explicit Analyzer(int bars, int fftSize = 2048);

    // samples: the newest fftSize() mono samples. dt: seconds since last call.
    void process(const float* samples, float sampleRate, float dt);

    // Smoothed bar heights and falling peak caps, each in 0..1.
    const std::vector<float>& levels() const { return levels_; }
    const std::vector<float>& peaks() const { return peaks_; }

    int fftSize() const { return fftSize_; }
    int barCount() const { return int(levels_.size()); }
    float barLowHz(int bar) const { return edges_[bar]; }
    float barHighHz(int bar) const { return edges_[bar + 1]; }

    // Let everything fall to zero smoothly (e.g. while paused / no song).
    void decay(float dt);

private:
    void computeEdges(float sampleRate);
    void smoothToward(const std::vector<float>& target, float dt);

    int fftSize_;
    float sampleRate_ = 0.f;
    std::vector<float> window_;
    std::vector<std::complex<float>> buf_;
    std::vector<float> edges_;  // bars + 1 frequencies (Hz)
    std::vector<float> target_;
    std::vector<float> levels_;
    std::vector<float> peaks_;
    std::vector<float> peakHold_;
};
