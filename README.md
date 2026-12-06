# Audio Visualizer

A desktop music player that shows the song as a live, pulsing visualization.
Plays **MP3, WAV, FLAC and OGG**.

## Build and run

You need **CMake 3.24+** and a C++17 compiler (Xcode command line tools on
macOS, Visual Studio on Windows, `g++`/`clang` on Linux). Everything else —
SDL2 and Dear ImGui — is downloaded automatically the first time you configure
(internet required once).

```bash
cmake -S . -B build
cmake --build build --config Release
```

Then run it (optionally with a song):

```bash
./build/AudioVisualizer path/to/song.mp3
```

On Windows the executable is `build\Release\AudioVisualizer.exe`.

Linux needs the usual SDL2 build packages for windowing/audio, e.g. on Ubuntu:
`sudo apt install build-essential cmake libx11-dev libxext-dev libasound2-dev libpulse-dev`.

### Faster builds with an installed SDL2 (optional)

SDL2 is built from source by default so the app has no external runtime
dependencies. If you already have SDL2 installed (e.g. `brew install sdl2`):

```bash
cmake -S . -B build -DAUDIOVIS_SYSTEM_SDL=ON
```

## Using it

- **Open a song:** drag a file onto the window, click **Open...**, or pass it on the command line.
- The **top bar** holds playback, volume and every display option as buttons:
  - **Base** (`B`): Circle, Curved or Flat — the band the music grows out of.
  - **Pulse** (`P`): Curve, Bars or Fuzzy.
  - **Color** (`C`): spectrum colors or monochrome.
  - **Fullscreen** (`F`, `Esc` to leave).
- The **bottom bar** shows the song title above the progress bar (drag to seek).
- `Space` play/pause · `←`/`→` seek 5 s · `O` open.

### Screenshot for development

`AUDIOVIS_SNAPSHOT=shot.bmp ./build/AudioVisualizer song.mp3` renders ~1.5 s
muted, saves a screenshot and exits (`AUDIOVIS_SNAPSHOT_SIZE=1600x900` sets the
window size).

## Tests

```bash
cd build && ctest --output-on-failure
```

## Project layout

| Path | What it is |
|------|-----------|
| `src/main.cpp` | Window, UI, and the per-frame loop (`frame()`, ready for Emscripten) |
| `src/audio_player.*` | Decoding + playback (miniaudio) |
| `src/analyzer.*` | FFT and spectrum bands |
| `src/shapes.*` | Base band geometry (circle / arc / flat) |
| `src/visualizer.*` | Drawing the pulses |
| `third_party/` | miniaudio, stb_vorbis, tinyfiledialogs (single-file libraries) |
