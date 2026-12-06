#pragma once
// Lock-free single-producer / single-consumer sample ring.
// The audio thread pushes; the render thread reads the most recent samples.
#include <atomic>
#include <cstddef>
#include <cstdint>

class SampleRing {
public:
    static constexpr size_t kCapacity = 8192;  // power of two
    static constexpr size_t kMask = kCapacity - 1;

    SampleRing() {
        for (auto& s : buf_) s.store(0.f, std::memory_order_relaxed);
    }

    // Audio thread.
    void push(const float* data, size_t n) {
        uint64_t w = written_.load(std::memory_order_relaxed);
        for (size_t i = 0; i < n; ++i)
            buf_[(w + i) & kMask].store(data[i], std::memory_order_relaxed);
        written_.store(w + n, std::memory_order_release);
    }

    // Render thread: copies the newest n samples (oldest first) into out.
    // Positions that were never written are returned as 0.
    void latest(float* out, size_t n) const {
        uint64_t w = written_.load(std::memory_order_acquire);
        for (size_t i = 0; i < n; ++i) {
            uint64_t back = n - i;  // how far behind the write head
            out[i] = (back > w || back > kCapacity)
                         ? 0.f
                         : buf_[(w - back) & kMask].load(std::memory_order_relaxed);
        }
    }

    void clear() {
        for (auto& s : buf_) s.store(0.f, std::memory_order_relaxed);
    }

private:
    std::atomic<float> buf_[kCapacity];
    std::atomic<uint64_t> written_{0};
};
