# Audio Visualizer Implementation Plan

> **For agentic workers:** REQUIRED SUB-SKILL: Use superpowers:subagent-driven-development (recommended) or superpowers:executing-plans to implement this plan task-by-task. Steps use checkbox (`- [ ]`) syntax for tracking.

**Goal:** SDL2 desktop audio player (MP3/WAV/FLAC/OGG) with animated spectrum bars + waveform, structured for a later Emscripten build.

**Architecture:** miniaudio decodes/plays and pushes mono samples into a lock-free ring buffer; an analyzer FFTs the latest window into log-spaced bars; SDL_Renderer draws them; ImGui draws controls. `main.cpp` drives everything from one `frame()` function.

**Tech Stack:** C++17, CMake, SDL2 (Homebrew), Dear ImGui (sdl2 + sdlrenderer2 backends), miniaudio, stb_vorbis, tinyfiledialogs.

**Spec:** `docs/superpowers/specs/2026-12-05-audio-visualizer-design.md`

## Global Constraints
- Formats: MP3, WAV, FLAC, OGG. No FFmpeg.
- No GLFW / OpenGL dependencies.
- Native-only code (tinyfiledialogs) wrapped in `#ifndef __EMSCRIPTEN__`.

## Review Focus
- Unsupported / corrupt file dropped → error message shown, previous song keeps playing or app stays idle; no crash.
- No song loaded → visualizer shows idle (flat) bars, controls disabled-ish, no crash.
- Song reaches the end → stops, position resets to 0, Play restarts it.
- Seeking while paused / to the very end → no crash, position clamps.
- Window resize → bars and controls re-layout to new size.

---

### Task 1: Build setup + vendored libs
**Files:** Modify `CMakeLists.txt`, `.gitignore`; Create `third_party/{miniaudio.h,stb_vorbis.c,tinyfiledialogs.{c,h}}`
- [ ] Download headers from official GitHub repos (mackron/miniaudio, nothings/stb, native-toolkit/libtinyfiledialogs).
- [ ] CMake: target `AudioVisualizer` with ImGui core + `imgui_impl_sdl2` + `imgui_impl_sdlrenderer2`, link SDL2 (+ macOS frameworks for miniaudio: CoreAudio, AudioToolbox, CoreFoundation). Test target `analyzer_tests` registered with CTest.
- [ ] `.gitignore` add `build/`, `.DS_Store`; `git rm -r --cached build`.

### Task 2: Analyzer (TDD)
**Files:** Create `src/ring_buffer.h`, `src/analyzer.{h,cpp}`, `tests/analyzer_tests.cpp`
**Produces:**
- `class SampleRing { void push(const float*, size_t); void latest(float* out, size_t n) const; }` (capacity 8192, single producer/consumer, atomic write index)
- `void fft(std::vector<std::complex<float>>& a)` (in-place radix-2, size power of 2)
- `class Analyzer { Analyzer(int bars, int fftSize=2048); void process(const float* samples, float sampleRate, float dt); const std::vector<float>& levels() const; const std::vector<float>& peaks() const; }` levels in 0..1
- [ ] Tests: FFT of a pure sine at bin k peaks at bin k; ring returns last n samples in order after wraparound; analyzer with 1 kHz sine at 44100 Hz → the bar containing 1 kHz is the max; silence → all levels ≈ 0.
- [ ] Implement; run `ctest` → PASS.

### Task 3: Audio player
**Files:** Create `src/audio_player.{h,cpp}` (miniaudio implementation compiled here, with stb_vorbis)
**Produces:** `class AudioPlayer { bool load(const std::string& path, std::string& err); void play(); void pause(); bool isPlaying() const; void seek(double sec); double position() const; double duration() const; void setVolume(float); const SampleRing& ring() const; float sampleRate() const; bool loaded() const; }`
- Device callback reads from decoder under a mutex-free design (decoder only touched in callback + seek guarded by `std::mutex`), applies volume, pushes mono mix to ring; at EOF stops and rewinds.

### Task 4: Visualizer + main loop
**Files:** Create `src/visualizer.{h,cpp}`; Rewrite `src/main.cpp`
**Produces:** `enum class VisMode { Bars, Line, Both }; void drawVisualizer(SDL_Renderer*, SDL_Rect area, const Analyzer&, const float* wave, size_t n, VisMode);`
- main: SDL window "Audio Visualizer" 1100x700 resizable, ImGui control bar at bottom (Open, Play/Pause, seek slider + mm:ss, volume, mode combo, file name, error text), drop file + argv[1], `frame()` function with `emscripten_set_main_loop` under `#ifdef __EMSCRIPTEN__`.
- [ ] Build, run with a generated test WAV, screenshot to verify bars animate.
