cmake_minimum_required(VERSION 3.15)
project(AudioVisualizer C CXX)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
    set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
if(EMSCRIPTEN)
    # Emscripten ships its own SDL2 port.
    set(SDL_FLAGS "-sUSE_SDL=2")
    add_compile_options(${SDL_FLAGS})
    add_link_options(${SDL_FLAGS})
    add_library(sdl2_iface INTERFACE)
else()
    find_package(SDL2 REQUIRED)
    add_library(sdl2_iface INTERFACE)
    if(TARGET SDL2::SDL2)
        target_link_libraries(sdl2_iface INTERFACE SDL2::SDL2)
    else()
        target_include_directories(sdl2_iface INTERFACE ${SDL2_INCLUDE_DIRS})
        target_link_libraries(sdl2_iface INTERFACE ${SDL2_LIBRARIES})
    endif()
endif()

# Dear ImGui (SDL2 platform + SDL_Renderer backend; both work under Emscripten)
add_library(imgui STATIC
    imgui/imgui.cpp
    imgui/imgui_draw.cpp
    imgui/imgui_tables.cpp
    imgui/imgui_widgets.cpp
    imgui/backends/imgui_impl_sdl2.cpp
    imgui/backends/imgui_impl_sdlrenderer2.cpp
)
target_include_directories(imgui PUBLIC imgui imgui/backends)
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
elseif(UNIX AND NOT EMSCRIPTEN)
    target_link_libraries(${PROJECT_NAME} PRIVATE pthread m dl)
endif()

if(EMSCRIPTEN)
    set_target_properties(${PROJECT_NAME} PROPERTIES SUFFIX ".html")
    target_link_options(${PROJECT_NAME} PRIVATE -sALLOW_MEMORY_GROWTH=1)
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
