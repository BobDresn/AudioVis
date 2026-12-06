// Audio Visualizer - SDL2 + Dear ImGui + miniaudio.
// Structured around a single frame() function so the same code can later be
// driven by emscripten_set_main_loop_arg for a WebAssembly build.
#include <SDL.h>

#include <algorithm>
#include <cfloat>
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

// Bar backgrounds match the visualizer's gradient so the screen reads as one piece.
const ImVec4 kTopBarBg{14 / 255.f, 12 / 255.f, 28 / 255.f, 1.f};
const ImVec4 kBottomBarBg{5 / 255.f, 5 / 255.f, 10 / 255.f, 1.f};
const ImVec4 kAccent{0.85f, 0.35f, 0.75f, 1.f};
const ImVec4 kAccentHover{0.95f, 0.45f, 0.85f, 1.f};

struct App {
    SDL_Window* window = nullptr;
    SDL_Renderer* renderer = nullptr;
    float dpiScale = 1.f;   // pixels per window point (2 on Retina)
    float fontScale = 1.f;  // dpiScale the font atlas was built for
    float topBarH = 0.f;    // measured each frame
    float bottomBarH = 0.f;

    AudioPlayer player;
    Analyzer analyzer{kBars};
    std::vector<float> samples;  // newest samples for analysis

    VisSettings vis;
    std::string songName;
    std::string message;  // errors / hints shown in the control bar
    float seekDrag = 0.f;
    bool seeking = false;

    // Developer aid: AUDIOVIS_SNAPSHOT=out.bmp renders ~90 frames muted, saves
    // a screenshot and quits (optional AUDIOVIS_SNAPSHOT_SIZE=1600x900).
    const char* snapshotPath = nullptr;
    int frameCount = 0;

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
    // Web build: the page (web/shell.html) opens a file picker, copies the
    // chosen file into the in-memory file system and calls audiovis_open().
    (void)app;
    EM_ASM({
        if (Module.audiovisPickFile) Module.audiovisPickFile();
    });
#endif
}

bool isFullscreen(const App& app) {
    return (SDL_GetWindowFlags(app.window) & SDL_WINDOW_FULLSCREEN) != 0;
}

void setFullscreen(App& app, bool on) {
    SDL_SetWindowFullscreen(app.window, on ? SDL_WINDOW_FULLSCREEN_DESKTOP : 0);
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
            if (e.key.keysym.sym == SDLK_f) setFullscreen(app, !isFullscreen(app));
            if (e.key.keysym.sym == SDLK_ESCAPE && isFullscreen(app)) setFullscreen(app, false);
            break;
    }
}

float buttonWidth(const char* label) {
    return ImGui::CalcTextSize(label, nullptr, true).x + ImGui::GetStyle().FramePadding.x * 2.f;
}

// Puts the next widget on the same line if `width` still fits, else wraps.
void flowSameLine(float width) {
    const float spacing = ImGui::GetStyle().ItemSpacing.x * 2.f;
    float right = ImGui::GetWindowPos().x + ImGui::GetWindowContentRegionMax().x;
    if (ImGui::GetItemRectMax().x + spacing + width <= right) ImGui::SameLine(0.f, spacing);
}

// A button that stays highlighted while its option is selected.
bool optionButton(const char* label, bool selected) {
    if (selected) {
        ImGui::PushStyleColor(ImGuiCol_Button, kAccent);
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, kAccentHover);
    }
    bool clicked = ImGui::Button(label);
    if (selected) ImGui::PopStyleColor(2);
    return clicked;
}

// "Label  [A][B][C]" row of option buttons. Returns the clicked index or -1.
int optionGroup(const char* title, const char* const* labels, int count, int selected,
                const char* tooltip) {
    float width = ImGui::CalcTextSize(title).x + ImGui::GetStyle().ItemSpacing.x;
    for (int i = 0; i < count; ++i) width += buttonWidth(labels[i]) + 2.f;
    flowSameLine(width);

    int clicked = -1;
    ImGui::BeginGroup();
    ImGui::AlignTextToFramePadding();
    ImGui::TextDisabled("%s", title);
    ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, {2.f, ImGui::GetStyle().ItemSpacing.y});
    for (int i = 0; i < count; ++i) {
        ImGui::SameLine(0.f, i == 0 ? 8.f : 2.f);
        if (optionButton(labels[i], i == selected)) clicked = i;
    }
    ImGui::PopStyleVar();
    ImGui::EndGroup();
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", tooltip);
    return clicked;
}

// Top: transport buttons, volume and every display option as buttons.
void drawTopBar(App& app, float winW) {
    AudioPlayer& p = app.player;
    ImGui::SetNextWindowPos({0.f, 0.f});
    ImGui::SetNextWindowSizeConstraints({winW, 0.f}, {winW, FLT_MAX});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, kTopBarBg);
    ImGui::Begin("TopBar", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings |
                     ImGuiWindowFlags_NoBringToFrontOnFocus);

    if (ImGui::Button("Open...")) showOpenDialog(app);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Open a song (O)");
    ImGui::SameLine();
    ImGui::BeginDisabled(!p.loaded());
    if (ImGui::Button(p.isPlaying() ? "Pause" : "Play", {70.f, 0.f})) p.togglePlay();
    ImGui::EndDisabled();
    if (ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenDisabled)) ImGui::SetTooltip("Play / pause (Space)");

    ImGui::SameLine();
    float vol = p.volume() * 100.f;
    ImGui::SetNextItemWidth(120.f);
    if (ImGui::SliderFloat("##vol", &vol, 0.f, 100.f, "Volume %.0f%%")) p.setVolume(vol / 100.f);

    static const char* baseLabels[] = {"Circle", "Curved", "Flat"};
    int b = optionGroup("Base", baseLabels, 3, int(app.vis.base), "Shape of the base band (B)");
    if (b >= 0) app.vis.base = BaseShape(b);

    static const char* pulseLabels[] = {"Curve", "Bars", "Fuzzy"};
    int pl = optionGroup("Pulse", pulseLabels, 3, int(app.vis.pulse), "How the music pulses (P)");
    if (pl >= 0) app.vis.pulse = PulseStyle(pl);

    flowSameLine(buttonWidth("Color"));
    if (optionButton("Color", app.vis.color)) app.vis.color = !app.vis.color;
    if (ImGui::IsItemHovered()) ImGui::SetTooltip("Spectrum colors or monochrome (C)");

    const bool fs = isFullscreen(app);
    const char* fsLabel = fs ? "Exit Fullscreen" : "Fullscreen";
    // Right-aligned; drops to its own row when the window is too narrow.
    float right = ImGui::GetWindowContentRegionMax().x - buttonWidth(fsLabel);
    float afterPrev = ImGui::GetItemRectMax().x - ImGui::GetWindowPos().x + ImGui::GetStyle().ItemSpacing.x * 2.f;
    if (afterPrev <= right)
        ImGui::SameLine(right);
    else
        ImGui::SetCursorPosX(right);  // cursor is already on the next row
    if (optionButton(fsLabel, fs)) setFullscreen(app, !fs);
    if (ImGui::IsItemHovered()) ImGui::SetTooltip(fs ? "Leave fullscreen (F / Esc)" : "Fill the screen (F)");

    app.topBarH = ImGui::GetWindowHeight();
    ImGui::GetWindowDrawList()->AddLine({0.f, app.topBarH - 1.f}, {winW, app.topBarH - 1.f},
                                        IM_COL32(255, 255, 255, 18));
    ImGui::End();
    ImGui::PopStyleColor();
}

// Bottom: song title, then the progress bar as the bottom-most row.
void drawBottomBar(App& app, float winW, float winH) {
    AudioPlayer& p = app.player;
    const ImGuiStyle& st = ImGui::GetStyle();
    const float h = ImGui::GetTextLineHeight() + st.ItemSpacing.y + ImGui::GetFrameHeight() +
                    st.WindowPadding.y * 2.f;
    ImGui::SetNextWindowPos({0.f, winH - h});
    ImGui::SetNextWindowSize({winW, h});
    ImGui::PushStyleColor(ImGuiCol_WindowBg, kBottomBarBg);
    ImGui::Begin("BottomBar", nullptr,
                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                     ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);

    // Title (or error), centred.
    const bool error = !app.message.empty();
    const char* title = error ? app.message.c_str()
                        : p.loaded() ? app.songName.c_str()
                                     : "No song loaded";
    float tw = ImGui::CalcTextSize(title).x;
    ImGui::SetCursorPosX(std::max(st.WindowPadding.x, (winW - tw) * 0.5f));
    if (error)
        ImGui::TextColored({1.f, 0.45f, 0.45f, 1.f}, "%s", title);
    else if (p.loaded())
        ImGui::TextUnformatted(title);
    else
        ImGui::TextDisabled("%s", title);

    // Progress bar with elapsed / total time.
    const float dur = float(p.duration());
    if (!app.seeking) app.seekDrag = float(p.position());
    std::string elapsed = formatTime(app.seeking ? app.seekDrag : p.position());
    std::string total = formatTime(dur);
    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(elapsed.c_str());
    ImGui::SameLine();
    float totalW = ImGui::CalcTextSize(total.c_str()).x;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x - totalW - st.ItemSpacing.x);
    ImGui::BeginDisabled(!p.loaded() || dur <= 0.f);
    ImGui::SliderFloat("##seek", &app.seekDrag, 0.f, std::max(dur, 0.001f), "");
    app.seeking = ImGui::IsItemActive();
    if (ImGui::IsItemDeactivatedAfterEdit()) p.seek(app.seekDrag);
    ImGui::EndDisabled();
    ImGui::SameLine();
    ImGui::TextUnformatted(total.c_str());

    app.bottomBarH = h;
    ImGui::GetWindowDrawList()->AddLine({0.f, winH - h}, {winW, winH - h}, IM_COL32(255, 255, 255, 18));
    ImGui::End();
    ImGui::PopStyleColor();
}

void saveSnapshot(App& app, int w, int h) {
    SDL_RenderSetScale(app.renderer, 1.f, 1.f);
    SDL_Surface* s = SDL_CreateRGBSurfaceWithFormat(0, w, h, 24, SDL_PIXELFORMAT_RGB24);
    if (s && SDL_RenderReadPixels(app.renderer, nullptr, SDL_PIXELFORMAT_RGB24, s->pixels, s->pitch) == 0)
        SDL_SaveBMP(s, app.snapshotPath);
    SDL_FreeSurface(s);
    app.running = false;
}

void frame(void* arg) {
    App& app = *static_cast<App*>(arg);

#ifdef __EMSCRIPTEN__
    // Web build: keep the canvas the size of the browser window (or iframe).
    if (!isFullscreen(app)) {
        int cssW = EM_ASM_INT({ return window.innerWidth; });
        int cssH = EM_ASM_INT({ return window.innerHeight; });
        int curW = 0, curH = 0;
        SDL_GetWindowSize(app.window, &curW, &curH);
        if (cssW > 0 && cssH > 0 && (cssW != curW || cssH != curH))
            SDL_SetWindowSize(app.window, cssW, cssH);
    }
#endif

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

    // Layout follows the window every frame (resize, fullscreen, Retina).
    int winW = 0, winH = 0, outW = 0, outH = 0;
    SDL_GetWindowSize(app.window, &winW, &winH);
    SDL_GetRendererOutputSize(app.renderer, &outW, &outH);
    if (winW > 0) app.dpiScale = float(outW) / float(winW);

    // UI.
    ImGui_ImplSDLRenderer2_NewFrame();
    ImGui_ImplSDL2_NewFrame();
    ImGui::NewFrame();
    drawTopBar(app, float(winW));
    drawBottomBar(app, float(winW), float(winH));
    SDL_FRect area{0.f, app.topBarH, float(winW),
                   std::max(1.f, float(winH) - app.topBarH - app.bottomBarH)};
    if (!app.player.loaded()) {
        const char* hint = "Drop a song here or click Open  (MP3, WAV, FLAC, OGG)";
        ImVec2 sz = ImGui::CalcTextSize(hint);
        ImGui::GetForegroundDrawList()->AddText(
            {(winW - sz.x) * 0.5f, area.y + area.h * 0.5f - sz.y * 0.5f}, IM_COL32(220, 220, 255, 200), hint);
    }
    ImGui::Render();

    // Draw.
    SDL_RenderSetScale(app.renderer, app.dpiScale, app.dpiScale);
    SDL_SetRenderDrawColor(app.renderer, 0, 0, 0, 255);
    SDL_RenderClear(app.renderer);
    drawVisualizer(app.renderer, area, app.analyzer, app.vis, app.time);
    ImGui_ImplSDLRenderer2_RenderDrawData(ImGui::GetDrawData(), app.renderer);
    if (app.snapshotPath && ++app.frameCount == 90) saveSnapshot(app, outW, outH);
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
    app.fontScale = app.dpiScale;
    const float size = 16.f * app.fontScale;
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
    io.FontGlobalScale = 1.f / app.fontScale;

    ImGui::StyleColorsDark();
    ImGuiStyle& s = ImGui::GetStyle();
    s.WindowRounding = 0.f;
    s.WindowBorderSize = 0.f;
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

#ifdef __EMSCRIPTEN__
App* gApp = nullptr;  // for audiovis_open(), called from JavaScript
#endif

}  // namespace

#ifdef __EMSCRIPTEN__
// Called by web/shell.html after it copies a picked or dropped file into the
// in-memory file system.
extern "C" EMSCRIPTEN_KEEPALIVE void audiovis_open(const char* path) {
    if (gApp && path) openSong(*gApp, path);
}
#endif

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
#ifndef __EMSCRIPTEN__
    SDL_SetWindowMinimumSize(app.window, 900, 560);  // web: the page decides the size
#endif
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

    if ((app.snapshotPath = SDL_getenv("AUDIOVIS_SNAPSHOT"))) {
        int w = 0, h = 0;
        if (const char* sz = SDL_getenv("AUDIOVIS_SNAPSHOT_SIZE"))
            if (std::sscanf(sz, "%dx%d", &w, &h) == 2) SDL_SetWindowSize(app.window, w, h);
    }

#ifdef __EMSCRIPTEN__
    gApp = &app;
#endif

    std::string err;
    if (!app.player.init(err)) app.message = err;
    if (app.snapshotPath) app.player.setVolume(0.f);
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
