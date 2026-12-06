// miniaudio + stb_vorbis implementation lives in this translation unit.
#define STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"
#define MA_NO_ENCODING
#define MA_NO_GENERATION
#define MINIAUDIO_IMPLEMENTATION
#include "miniaudio.h"
#undef STB_VORBIS_HEADER_ONLY
#include "stb_vorbis.c"

#include "audio_player.h"

#include <algorithm>
#include <vector>

namespace {
constexpr uint32_t kChannels = 2;
}

struct AudioPlayer::Impl {
    ma_device device{};
    bool deviceReady = false;
    ma_decoder* decoder = nullptr;  // heap-allocated: ma_decoder must not be copied
    std::vector<float> mono;  // scratch for the ring buffer
};

AudioPlayer::AudioPlayer() : impl_(std::make_unique<Impl>()) {}

AudioPlayer::~AudioPlayer() {
    if (impl_->deviceReady) ma_device_uninit(&impl_->device);
    if (impl_->decoder) {
        ma_decoder_uninit(impl_->decoder);
        delete impl_->decoder;
    }
}

bool AudioPlayer::init(std::string& err) {
    ma_device_config cfg = ma_device_config_init(ma_device_type_playback);
    cfg.playback.format = ma_format_f32;
    cfg.playback.channels = kChannels;
    cfg.sampleRate = 0;  // use the device's native rate; the decoder resamples
    cfg.dataCallback = [](ma_device* d, void* out, const void* in, ma_uint32 n) {
        dataCallback(d, out, in, n);
    };
    cfg.pUserData = this;

    if (ma_device_init(nullptr, &cfg, &impl_->device) != MA_SUCCESS) {
        err = "Could not open an audio output device.";
        return false;
    }
    impl_->deviceReady = true;
    sampleRate_ = impl_->device.sampleRate;
    impl_->mono.resize(4096);

    if (ma_device_start(&impl_->device) != MA_SUCCESS) {
        err = "Could not start the audio output device.";
        return false;
    }
    return true;
}

bool AudioPlayer::load(const std::string& path, std::string& err) {
    if (!impl_->deviceReady) {
        err = "Audio device is not available.";
        return false;
    }

    // Decode into a temporary first so a bad file leaves the current song alone.
    ma_decoder_config cfg = ma_decoder_config_init(ma_format_f32, kChannels, sampleRate_);
    auto* fresh = new ma_decoder;
    if (ma_decoder_init_file(path.c_str(), &cfg, fresh) != MA_SUCCESS) {
        delete fresh;
        err = "Can't play that file. Supported formats: MP3, WAV, FLAC, OGG.";
        return false;
    }
    ma_uint64 length = 0;
    if (ma_decoder_get_length_in_pcm_frames(fresh, &length) != MA_SUCCESS) length = 0;

    ma_decoder* old = nullptr;
    {
        std::lock_guard<std::mutex> lock(decoderMutex_);
        old = impl_->decoder;
        impl_->decoder = fresh;
        lengthFrames_ = length;
        cursor_.store(0);
        ring_.clear();
    }
    if (old) {
        ma_decoder_uninit(old);
        delete old;
    }
    loaded_.store(true);
    playing_.store(true);
    return true;
}

void AudioPlayer::play() {
    if (loaded_.load()) playing_.store(true);
}

void AudioPlayer::pause() { playing_.store(false); }

void AudioPlayer::seek(double seconds) {
    if (!loaded_.load()) return;
    std::lock_guard<std::mutex> lock(decoderMutex_);
    double maxSec = lengthFrames_ ? double(lengthFrames_) / sampleRate_ : seconds;
    seconds = std::clamp(seconds, 0.0, maxSec);
    ma_uint64 frame = ma_uint64(seconds * sampleRate_);
    if (ma_decoder_seek_to_pcm_frame(impl_->decoder, frame) == MA_SUCCESS)
        cursor_.store(frame);
}

double AudioPlayer::position() const { return double(cursor_.load()) / sampleRate_; }

double AudioPlayer::duration() const { return double(lengthFrames_) / sampleRate_; }

void AudioPlayer::dataCallback(void* device, void* out, const void*, uint32_t frames) {
    auto* dev = static_cast<ma_device*>(device);
    static_cast<AudioPlayer*>(dev->pUserData)->render(static_cast<float*>(out), frames);
}

// Runs on the audio thread. Never blocks: if the main thread holds the decoder
// (loading / seeking) we output one buffer of silence instead.
void AudioPlayer::render(float* out, uint32_t frames) {
    std::fill(out, out + size_t(frames) * kChannels, 0.f);
    if (!playing_.load()) return;

    std::unique_lock<std::mutex> lock(decoderMutex_, std::try_to_lock);
    if (!lock.owns_lock() || !impl_->decoder) return;

    ma_uint64 got = 0;
    ma_decoder_read_pcm_frames(impl_->decoder, out, frames, &got);
    cursor_.fetch_add(got);

    // Publish a mono copy (before volume) for the visualizer.
    for (ma_uint64 done = 0; done < got;) {
        size_t n = size_t(std::min<ma_uint64>(got - done, impl_->mono.size()));
        const float* src = out + done * kChannels;
        for (size_t i = 0; i < n; ++i)
            impl_->mono[i] = 0.5f * (src[i * 2] + src[i * 2 + 1]);
        ring_.push(impl_->mono.data(), n);
        done += n;
    }

    const float vol = volume_.load();
    for (size_t i = 0; i < size_t(got) * kChannels; ++i) out[i] *= vol;

    if (got < frames) {  // end of song: stop and rewind so Play restarts it
        playing_.store(false);
        ma_decoder_seek_to_pcm_frame(impl_->decoder, 0);
        cursor_.store(0);
    }
}
