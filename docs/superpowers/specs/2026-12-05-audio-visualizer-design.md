# Audio Visualizer — Design

## Intent
A desktop audio player that opens a song and shows it as animated, bouncing
spectrum bars / waveform lines. Built so it can later be compiled to
WebAssembly (Emscripten) and run in a browser, like CircleGame.

## Goals
- Open MP3, WAV, FLAC, OGG files (drag & drop, command line, native Open dialog).
- Play / pause, seek, volume, show song name and elapsed/total time.
- Visualize the spectrum (64 log-spaced bands, smoothed, with peak caps) as a
  pulse growing out of a base band:
  - Base band: Circle (default; spectrum mirrored, radius breathes with bass),
    Curved (upward arch), Flat.
  - Pulse style: Curve (default; one smooth glowing curve), Bars, Fuzzy
    (shimmering strands).
  - Color toggle: spectrum gradient vs. monochrome white.
  - Curved and Flat bands span the full width; all layout follows the window
    size every frame, including fullscreen (F / Esc).
  - Layout: top bar = Open, Play/Pause, Volume, option buttons (no dropdowns),
    Fullscreen; bottom bar = song title above the progress bar (bottom-most).
  - Shortcuts: B / P / C cycle base, pulse, color. (Revised 2026-12-05;
    replaces the original Bars/Line/Both + waveform design.)

## Non-goals
- M4A/AAC (would need FFmpeg; decided against).
- Playlists, the web build itself (only structured for it).

## Approaches
- **SDL2 + SDL_Renderer + ImGui (chosen)** — matches CircleGame; SDL2 and the
  ImGui SDL2/SDLRenderer2 backends both work under Emscripten.
- OpenGL rendering — more power than needed, complicates the web port.
- FFmpeg decoding — covers AAC but heavy and painful in WASM. Rejected.

## Design
- Libraries: SDL2, Dear ImGui (sdl2 + sdlrenderer2 backends), miniaudio +
  stb_vorbis (vendored in `third_party/`), tinyfiledialogs (desktop only),
  hand-written radix-2 FFT. GLFW / OpenGL removed.
- `audio_player.{h,cpp}`: miniaudio decoder + device; the device callback
  reads frames, applies volume, and pushes a mono copy into a lock-free ring
  buffer for analysis.
- `analyzer.{h,cpp}`: takes the latest 2048 samples, Hann window, FFT,
  maps to log-spaced bars in dB, smoothing + peak caps.
- `visualizer.{h,cpp}`: draws bars, peaks and waveform with SDL_Renderer.
- `main.cpp`: app state + a single `frame()` function so
  `emscripten_set_main_loop` can drive it later.
- Cleanup: window title, `build/` added to `.gitignore` and untracked.

## Left to the builder
Colors, exact bar count/smoothing constants, layout of the control bar.
