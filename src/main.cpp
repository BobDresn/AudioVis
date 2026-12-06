// Audio Visualizer - SDL2 + Dear ImGui + miniaudio.
// Structured around a single frame() function so the same code can later be
// driven by emscripten_set_main_loop_arg for a WebAssembly build.
#include <SDL.h>

#include <algorithm>
#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

#include "analyzer.h"
#include "audio_player.h"
#include "imgui.h"
#include "imgui_impl_sdl2.h"
#include "imgui_impl_sdlrenderer2.h"
#include "visualizer.h"

#ifdef __EMSCRIPTEN__
#include <emscripten.h>
#else
#include "tinyfiledialogs.h"
#endif

namespace {

constexpr int kBars = 64;
constexpr float kControlsHeight = 92.f;

struct App {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    float dpiScale = 1.f;

    AudioPlayer player;
    Analyzer analyzer{kBars};
    std::vector<float> samples;  // newest samples for analysis

    VisSettings vis;
    std::string songName;
    std::string message;  // errors / hints shown in the control bar
    float seekDrag = 0.f;
    bool seeking = false;

    Uint64 lastTicks = 0;
    float time = 0.f;
    bool running = true;
};

std::string fileNameOf(const std::string& path) {
    size_t slash = path.find_last_of("/\\");
    return slash == std::string::npos ? path : path.substr(slash + 1);
}

std::string formatTime(double sec) {
    if (!(sec >= 0.0)) sec = 0.0;
    int s = int(sec);
    char buf[16];
    std::snprintf(buf, sizeof buf, "%d:%02d", s / 60, s % 60);
    return buf;
}

void openSong(App& app, const std::string& path) {
    std::string err;
    if (app.player.load(path, err)) {
        app.songName = fileNameOf(path);
        app.message.clear();
        SDL_SetWindowTitle(app.window, ("Audio Visualizer - " + app.songName).c_str());
    } else {
        app.message = fileNameOf(path) + ": " + err;
    }
}

void showOpenDialog(App& app) {
#ifndef __EMSCRIPTEN__
    const char* patterns[] = {"*.mp3", "*.wav", "*.flac", "*.ogg"};
    const char* path = tinyfd_openFileDialog("Open a song", "", 4, patterns,
                                             "Audio files (mp3, wav, flac, ogg)", 0);
    if (path) openSong(app, path);
#else
    (void)app;  // web build: replace with an <input type="file"> hook
#endif
}

void handleEvent(App& app, const SDL_Event& e) {
    ImGui_ImplSDL2_ProcessEvent(&e);
    switch (e.type) {
        case SDL_QUIT:
            app.running = false;
            break;
        case SDL_WINDOWEVENT:
            if (e.window.event == SDL_WINDOWEVENT_CLOSE &&
                e.window.windowID == SDL_GetWindowID(app.window))
                app.running = false;
            break;
        case SDL_DROPFILE:
            openSong(app, e.drop.file);
            SDL_free(e.drop.file);
            break;
        case SDL_KEYDOWN:
            if (ImGui::GetIO().WantCaptureKeyboard) break;
            if (e.key.keysym.sym == SDLK_SPACE) app.player.togglePlay();
            if (e.key.keysym.sym == SDLK_RIGHT) app.player.seek(app.player.position() + 5.0);
            if (e.key.keysym.sym == SDLK_LEFT) app.player.seek(app.player.position() - 5.0);
            if (e.key.keysym.sym == SDLK_o) showOpenDialog(app);
            if (e.key.keysym.sym == SDLK_b) app.vis.base = BaseShape((int(app.vis.base) + 1) % 3);
            if (e.key.keysym.sym == SDLK_p) app.vis.pulse = PulseStyle((int(app.vis.pulse) + 1) % 3);
            if (e.key.keysym.sym == SDLK_c) app.vis.color = !app.vis.color;
            break;
    }
}

void drawControls(App& app, float winW, float winH) {
    ImGui::SetNextWindowPos({0.f, winH - kControlsHeight});
    ImGui::SetNextWindowSize({winW, kControlsHeight});
    ImGui::Begin("Controls", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    AudioPlayer& p = app.player;
    const bool loaded = p.loaded();
    const float dur = float(p.duration());

    // Row 1: seek bar with elapsed / total time.
    if (!app.seeking) app.seekDrag = float(p.position());
    std::string elapsed = formatTime(app.seeking ? app.seekDrag : p.position());
    std::string total = formatTime(dur);
    ImGui::TextUnformatted(elapsed.c_str());
    ImGui::SameLine();
    float totalW = ImGui::CalcTextSize(total.c_str()).x;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - totalW - ImGui::GetStyle().ItemSpacing.x);
    ImGui::BeginDisabled(!loaded || dur <= 0.f);
    ImGui::SliderFloat("##seek", &app.seekDrag, 0.f, std::max(dur, 0.001f), "");
    app.seeking = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit()) p.seek(app.seekDrag);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextUnformatted(total.c_str());

    ImGui::Spacing();

    // Row 2: buttons, volume, mode, song name / message.
#ifndef __EMSCRIPTEN__
    if (ImGui::Button("Open...")) showOpenDialog(app);
    ImGui::SameLine();
#endif
    ImGui::BeginDisabled(!loaded);
    if (ImGui::Button(p.isPlaying() ? "Pause" : " Play ", {70.f, 0.f})) p.togglePlay();
    ImGui::EndDisabled();

    ImGui::SameLine();
    float vol = p.volume() * 100.f;
    ImGui::SetNextItemWidth(130.f);
    if (ImGui::SliderFloat("##vol", &vol, 0.f, 100.f, "Volume %.0f%%")) p.setVolume(vol / 100.f);

    // Display options.
    ImGui::SameLine();
    int base = int(app.vis.base);
    ImGui::SetNextItemWidth(150.f);
    if (ImGui::Combo("##base", &base, "Base: Circle\0Base: Curved\0Base: Flat\0"))
        app.vis.base = BaseShape(base);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Shape of the base band (B)");

    ImGui::SameLine();
    int pulse = int(app.vis.pulse);
    ImGui::SetNextItemWidth(150.f);
    if (ImGui::Combo("##pulse", &pulse, "Pulse: Curve\0Pulse: Bars\0Pulse: Fuzzy\0"))
        app.vis.pulse = PulseStyle(pulse);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("How the music pulses out of the band (P)");

    ImGui::SameLine();
    ImGui::Checkbox("Color", &app.vis.color);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Spectrum colors or monochrome (C)");

    ImGui::SameLine();
    if (!app.message.empty())
        ImGui::TextColored({1.f, 0.45f, 0.45f, 1.f}, "%s", app.message.c_str());
    else if (loaded)
        ImGui::TextUnformatted(app.songName.c_str());
    else
        ImGui::TextDisabled("No song loaded");

    ImGui::End();
}

void frame(void* arg) {
    App& app = *static_cast<App*>(arg);

    SDL_Event e;
    while (SDL_PollEvent(&e)) handleEvent(app, e);

    Uint64 now = SDL_GetPerformanceCounter();
    float dt = app.lastTicks ? float(now - app.lastTicks) / float(SDL_GetPerformanceFrequency()) : 0.016f;
    dt = std::min(dt, 0.1f);
    app.lastTicks = now;
    app.time += dt;

    // Analysis.
    const bool playing = app.player.isPlaying();
    app.player.ring().latest(app.samples.data(), app.samples.size());
    if (playing)
        app.analyzer.process(app.samples.data(), app.player.sampleRate(), dt);
    else
        app.analyzer.decay(dt);

    // UI.
    int winW = 0, winH = 0;
    SDL_GetWindowSize(app.window, &winW, &winH);
    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    drawControls(app, float(winW), float(winH));
    if (!app.player.loaded()) {
        const char* hint = "Drop a song here or click Open  (MP3, WAV, FLAC, OGG)";
        ImVec2 sz = ImGui::CalcTextSize(hint);
        ImGui::GetForegroundDrawList()->AddText(
            {(winW - sz.x) * 0.5f, (winH - kControlsHeight) * 0.42f}, IM_COL32(220, 220, 255, 200), hint);
    }
    ImGui::Render();

    // Draw.
    SDL_RenderSetScale(app.renderer, app.dpiScale, app.dpiScale);
    SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
    SDL_RenderClear(app.renderer);
    SDL_FRect area{0.f, 0.f, float(winW), float(winH) - kControlsHeight};
    drawVisualizer(app.renderer, area, app.analyzer, app.vis, app.time);
    ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), app.renderer);
    SDL_RenderPresent(app.renderer);

#ifdef __EMSCRIPTEN__
    if (!app.running) emscripten_cancel_main_loop();
#endif
}

void setupStyle(App& app) {
    ImGuiIO& io = ImGui::GetIO();
    io.IniFilename = nullptr;

    // Rasterise the font at the display's pixel density so text stays sharp on
    // Retina screens, then scale it back down to window coordinates.
    const float size = 16.f * app.dpiScale;
    ImFontConfig cfg;
    cfg.OversampleH = 2;
    const char* fontCandidates[] = {
        "/System/Library/Fonts/Supplemental/Arial.ttf",  // macOS
        "C:\\Windows\\Fonts\\segoeui.ttf",               // Windows
        "/usr/share/fonts/truetype/dejavu/DejaVuSans.ttf",
    };
    bool loadedFont = false;
    for (const char* f : fontCandidates) {
        if (SDL_RWops* rw = SDL_RWFromFile(f, "rb")) {
            SDL_RWclose(rw);
            loadedFont = io.Fonts->AddFontFromFileTTF(f, size, &cfg) != nullptr;
            if (loadedFont) break;
        }
    }
    if (!loadedFont) {
        cfg.SizePixels = size;
        io.Fonts->AddFontDefault(&cfg);
    }
    io.FontGlobalScale = 1.f / app.dpiScale;

    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.f;
    s.FrameRounding = 6.f;
    s.GrabRounding = 6.f;
    s.FramePadding = {10.f, 6.f};
    s.WindowPadding = {14.f, 12.f};
    s.ItemSpacing = {10.f, 8.f};
    s.GrabMinSize = 14.f;
    ImVec4* c = s.Colors;
    c[ImGuiCol_WindowBg] = {0.06f, 0.06f, 0.10f, 0.96f};
    c[ImGuiCol_FrameBg] = {0.16f, 0.16f, 0.24f, 1.f};
    c[ImGuiCol_FrameBgHovered] = {0.22f, 0.22f, 0.34f, 1.f};
    c[ImGuiCol_FrameBgActive] = {0.26f, 0.26f, 0.40f, 1.f};
    c[ImGuiCol_SliderGrab] = {0.45f, 0.45f, 1.f, 1.f};
    c[ImGuiCol_SliderGrabActive] = {1.f, 0.35f, 0.70f, 1.f};
    c[ImGuiCol_Button] = {0.30f, 0.30f, 0.70f, 1.f};
    c[ImGuiCol_ButtonHovered] = {0.40f, 0.40f, 0.85f, 1.f};
    c[ImGuiCol_ButtonActive] = {1.f, 0.35f, 0.70f, 1.f};
    c[ImGuiCol_Header] = {0.30f, 0.30f, 0.70f, 1.f};
    c[ImGuiCol_HeaderHovered] = {0.40f, 0.40f, 0.85f, 1.f};
    c[ImGuiCol_PopupBg] = {0.08f, 0.08f, 0.14f, 0.98f};
}

}  // namespace

int main(int argc, char** argv) {
    SDL_SetHint(SDL_HINT_RENDER_SCALE_QUALITY, "1");
    if (SDL_Init(SDL_INIT_VIDEO | SDL_INIT_EVENTS | SDL_INIT_TIMER) != 0) {
        std::fprintf(stderr, "SDL_Init failed: %s\n", SDL_GetError());
        return 1;
    }

    static App app;  // static: outlives main() when driven by Emscripten
    app.samples.assign(app.analyzer.fftSize(), 0.f);

    app.window = SDL_CreateWindow("Audio Visualizer", SDL_WINDOWPOS_CENTERED, SDL_WINDOWPOS_CENTERED,
                                  1100, 700,
                                  SDL_WINDOW_SHOWN | SDL_WINDOW_RESIZABLE | SDL_WINDOW_ALLOW_HIGHDPI);
    if (!app.window) {
        std::fprintf(stderr, "SDL_CreateWindow failed: %s\n", SDL_GetError());
        return 1;
    }
    SDL_SetWindowMinimumSize(app.window, 900, 560);
    app.renderer = SDL_CreateRenderer(app.window, -1, SDL_RENDERER_ACCELERATED | SDL_RENDERER_PRESENTVSYNC);
    if (!app.renderer) {
        std::fprintf(stderr, "SDL_CreateRenderer failed: %s\n", SDL_GetError());
        return 1;
    }
    int outW = 0, winW = 0, h = 0;
    SDL_GetRendererOutputSize(app.renderer, &outW, &h);
    SDL_GetWindowSize(app.window, &winW, &h);
    app.dpiScale = winW > 0 ? float(outW) / float(winW) : 1.f;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    setupStyle(app);
    ImGui_ImplSDL2_InitForSDLRenderer(app.window, app.renderer);
    ImGui_ImplSDLRenderer2_Init(app.renderer);

    std::string err;
    if (!app.player.init(err)) app.message = err;
    if (argc > 1) openSong(app, argv[1]);

#ifdef __EMSCRIPTEN__
    emscripten_set_main_loop_arg(frame, &app, 0, true);
#else
    while (app.running) frame(&app);

    ImGui_ImplSDLRenderer2_Shutdown();
    ImGui_ImplSDL2_Shutdown();
    ImGui::DestroyContext();
    SDL_DestroyRenderer(app.renderer);
    SDL_DestroyWindow(app.window);
    SDL_Quit();
#endif
    return 0;
}
