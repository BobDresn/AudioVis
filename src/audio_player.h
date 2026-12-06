#pragma once
#include <atomic>
#include <cstdint>
#include <memory>
#include <mutex>
#include <string>

#include "ring_buffer.h"

// Decodes and plays one song at a time (MP3 / WAV / FLAC / OGG via miniaudio).
// The newest mono samples (pre-volume) are published to ring() for visuals.
class AudioPlayer {
public:
    AudioPlayer();
    ~AudioPlayer();
    AudioPlayer(const AudioPlayer&) = delete;
    AudioPlayer& operator=(const AudioPlayer&) = delete;

    // Opens the audio output device. Returns false and fills err on failure.
    bool init(std::string& err);

    // Loads a song (replacing the current one only on success) and starts it.
    bool load(const std::string& path, std::string& err);

    void play();
    void pause();
    void togglePlay() { isPlaying() ? pause() : play(); }
    bool isPlaying() const { return playing_.load(); }
    bool loaded() const { return loaded_.load(); }

    void seek(double seconds);
    double position() const;  // seconds
    double duration() const;  // seconds (0 if unknown)

    void setVolume(float v) { volume_.store(v); }
    float volume() const { return volume_.load(); }

    float sampleRate() const { return float(sampleRate_); }
    const SampleRing& ring() const { return ring_; }

private:
    struct Impl;  // hides miniaudio types from the rest of the app
    static void dataCallback(void* device, void* out, const void* in, uint32_t frames);
    void render(float* out, uint32_t frames);

    std::unique_ptr<Impl> impl_;
    std::mutex decoderMutex_;  // guards the decoder (load/seek vs. audio thread)
    std::atomic<bool> playing_{false};
    std::atomic<bool> loaded_{false};
    std::atomic<float> volume_{0.8f};
    std::atomic<uint64_t> cursor_{0};  // frames played
    uint64_t lengthFrames_ = 0;
    uint32_t sampleRate_ = 48000;
    SampleRing ring_;
};
