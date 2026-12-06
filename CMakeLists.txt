cmake_minimum_required(VERSION 3.24)
project(AudioVisualizer C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
    set(CMAKE_BUILD_TYPE Release)
endif()

include(FetchContent)

# By default SDL2 is downloaded and built from source and linked statically, so
# the app runs on machines that don't have SDL2 installed. Turn this on to use
# an SDL2 that is already installed (e.g. Homebrew) for faster first builds.
option(AUDIOVIS_SYSTEM_SDL "Use an installed SDL2 instead of building it" OFF)

# ---------------------------------------------------------------------------
# SDL2
# ---------------------------------------------------------------------------
add_library(sdl2_iface INTERFACE)
if(EMSCRIPTEN)
    # Emscripten ships its own SDL2 port.
    target_compile_options(sdl2_iface INTERFACE "-sUSE_SDL=2")
    target_link_options(sdl2_iface INTERFACE "-sUSE_SDL=2")
elseif(AUDIOVIS_SYSTEM_SDL)
    find_package(SDL2 REQUIRED)
    if(TARGET SDL2::SDL2)
        target_link_libraries(sdl2_iface INTERFACE SDL2::SDL2)
    else()
        target_include_directories(sdl2_iface INTERFACE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(sdl2_iface INTERFACE ${SDL2_LIBRARIES})
    endif()
else()
    set(SDL_SHARED OFF CACHE BOOL "" FORCE)
    set(SDL_STATIC ON CACHE BOOL "" FORCE)
    set(SDL_TEST OFF CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_INSTALL ON CACHE BOOL "" FORCE)
    set(SDL2_DISABLE_UNINSTALL ON CACHE BOOL "" FORCE)
    FetchContent_Declare(SDL2
        URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.10/SDL2-2.30.10.tar.gz
        URL_HASH SHA256=f59adf36a0fcf4c94198e7d3d776c1b3824211ab7aeebeb31fe19836661196aa
        DOWNLOAD_EXTRACT_TIMESTAMP TRUE
    )
    FetchContent_MakeAvailable(SDL2)
    target_link_libraries(sdl2_iface INTERFACE SDL2::SDL2-static)
endif()
if(TARGET SDL2::SDL2main)
    target_link_libraries(sdl2_iface INTERFACE SDL2::SDL2main)  # Windows entry point
endif()

# ---------------------------------------------------------------------------
# Dear ImGui (downloaded; SDL2 platform + SDL_Renderer backends)
# ---------------------------------------------------------------------------
FetchContent_Declare(imgui
    URL https://github.com/ocornut/imgui/archive/refs/tags/v1.91.8.tar.gz
    URL_HASH SHA256=db3a2e02bfd6c269adf0968950573053d002f40bdfb9ef2e4a90bce804b0f286
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE
)
FetchContent_MakeAvailable(imgui)  # no CMakeLists.txt upstream: just downloads

add_library(imgui STATIC
    ${imgui_SOURCE_DIR}/imgui.cpp
    ${imgui_SOURCE_DIR}/imgui_draw.cpp
    ${imgui_SOURCE_DIR}/imgui_tables.cpp
    ${imgui_SOURCE_DIR}/imgui_widgets.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdl2.cpp
    ${imgui_SOURCE_DIR}/backends/imgui_impl_sdlrenderer2.cpp
)
target_include_directories(imgui PUBLIC ${imgui_SOURCE_DIR} ${imgui_SOURCE_DIR}/backends)
target_link_libraries(imgui PUBLIC sdl2_iface)

# ---------------------------------------------------------------------------
# Analyzer + shape geometry (pure C++, no SDL) - shared by the app and the tests
# ---------------------------------------------------------------------------
add_library(analyzer STATIC src/analyzer.cpp src/shapes.cpp)
target_include_directories(analyzer PUBLIC src)

# ---------------------------------------------------------------------------
# App
# ---------------------------------------------------------------------------
set(APP_SOURCES
    src/main.cpp
    src/audio_player.cpp
    src/visualizer.cpp
)
if(NOT EMSCRIPTEN)
    list(APPEND APP_SOURCES third_party/tinyfiledialogs.c)
endif()

add_executable(${PROJECT_NAME} ${APP_SOURCES})
target_include_directories(${PROJECT_NAME} PRIVATE src third_party)
target_link_libraries(${PROJECT_NAME} PRIVATE imgui analyzer sdl2_iface)

if(APPLE)
    target_link_libraries(${PROJECT_NAME} PRIVATE
        "-framework CoreFoundation"
        "-framework CoreAudio"
        "-framework AudioToolbox"
    )
elseif(WIN32)
    target_link_libraries(${PROJECT_NAME} PRIVATE comdlg32 ole32)  # file dialog
elseif(UNIX AND NOT EMSCRIPTEN)
    target_link_libraries(${PROJECT_NAME} PRIVATE pthread m dl)
endif()

if(EMSCRIPTEN)
    # Web build -> index.html / index.js / index.wasm, ready for GitHub Pages.
    set_target_properties(${PROJECT_NAME} PROPERTIES OUTPUT_NAME "index" SUFFIX ".html")
    target_link_options(${PROJECT_NAME} PRIVATE
        -sALLOW_MEMORY_GROWTH=1
        -sFORCE_FILESYSTEM=1                         # songs are copied into an in-memory FS
        # FS + ccall: used by web/shell.html. HEAPF32: miniaudio's Web Audio
        # callback reads Module.HEAPF32, which newer Emscripten only exposes
        # when exported (without it: silent audio and a frozen visualizer).
        "-sEXPORTED_RUNTIME_METHODS=['FS','ccall','HEAPF32']"
        "--shell-file=${CMAKE_SOURCE_DIR}/web/shell.html"
    )
    set_property(TARGET ${PROJECT_NAME} APPEND PROPERTY LINK_DEPENDS "${CMAKE_SOURCE_DIR}/web/shell.html")
endif()

# ---------------------------------------------------------------------------
# Tests
# ---------------------------------------------------------------------------
if(NOT EMSCRIPTEN)
    enable_testing()
    add_executable(analyzer_tests tests/analyzer_tests.cpp)
    target_link_libraries(analyzer_tests PRIVATE analyzer)
    add_test(NAME analyzer_tests COMMAND analyzer_tests)
endif()
