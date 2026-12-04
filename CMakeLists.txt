# CMakeLists.txt for OpenBoard (based on the FrameworkSDL SDL3_Base_Rev5 template)
#
# Linux (default, like FrameworkSDL): build SDL3 and SDL3_ttf once with
#   libuarys/SDL3/SDL3_Libs_Buildscript.sh   (run it inside libuarys/SDL3)
# then:
#   cmake -S . -B build
#   cmake --build build
#
# Where SDL3 and SDL3_ttf come from (checked in this order):
#   1. OPENBOARD_FETCH_SDL=ON          download and build them with the project
#                                      (easiest way on Windows and macOS)
#   2. libuarys/SDL3/SDL3_Libuarys/    the trees built by the build script
#   3. the normal CMake search          system packages, or CMAKE_PREFIX_PATH /
#                                      SDL3_DIR / SDL3_ttf_DIR pointing at a
#                                      downloaded SDL3 development package

cmake_minimum_required(VERSION 3.20)

project(OpenBoard VERSION 1.0.0 LANGUAGES C CXX)

option(OPENBOARD_FETCH_SDL "Download and build SDL3 and SDL3_ttf together with OpenBoard" OFF)
option(ENABLE_LOGGING "Enable logging" ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# ---------------------------------------------------------------------------
# SDL3 and SDL3_ttf
# ---------------------------------------------------------------------------
set(SDL3_LIBS_ROOT "${CMAKE_SOURCE_DIR}/libuarys/SDL3/SDL3_Libuarys" CACHE PATH
    "Folder with the SDL3 trees built by SDL3_Libs_Buildscript.sh")

if(OPENBOARD_FETCH_SDL)
  include(FetchContent)
  set(SDL_SHARED ON CACHE BOOL "" FORCE)
  set(SDL_STATIC OFF CACHE BOOL "" FORCE)
  set(SDL_TEST_LIBRARY OFF CACHE BOOL "" FORCE)
  set(SDL_TESTS OFF CACHE BOOL "" FORCE)
  set(SDL_EXAMPLES OFF CACHE BOOL "" FORCE)
  set(SDLTTF_VENDORED ON CACHE BOOL "" FORCE)      # FreeType (and HarfBuzz) are built too
  set(SDLTTF_SAMPLES OFF CACHE BOOL "" FORCE)
  set(SDLTTF_INSTALL OFF CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL3
    GIT_REPOSITORY https://github.com/libsdl-org/SDL.git
    GIT_TAG release-3.4.22
    GIT_SHALLOW TRUE)
  FetchContent_MakeAvailable(SDL3)
  FetchContent_Declare(SDL3_ttf
    GIT_REPOSITORY https://github.com/libsdl-org/SDL_ttf.git
    GIT_TAG release-3.2.2
    GIT_SHALLOW TRUE
    GIT_SUBMODULES_RECURSE TRUE)
  FetchContent_MakeAvailable(SDL3_ttf)
  message(STATUS "SDL3       : downloaded (FetchContent)")
elseif(EXISTS "${SDL3_LIBS_ROOT}/SDL/build/SDL3Config.cmake")
  # Like FrameworkSDL: ONLY the self-built trees, never an older system SDL3
  find_package(SDL3 REQUIRED CONFIG PATHS "${SDL3_LIBS_ROOT}/SDL/build" NO_DEFAULT_PATH)
  find_package(SDL3_ttf REQUIRED CONFIG PATHS "${SDL3_LIBS_ROOT}/SDL_ttf/build" NO_DEFAULT_PATH)
  message(STATUS "SDL3       : ${SDL3_VERSION}  (${SDL3_DIR})")
  message(STATUS "SDL3_ttf   : ${SDL3_ttf_VERSION}  (${SDL3_ttf_DIR})")
else()
  find_package(SDL3 REQUIRED CONFIG)
  find_package(SDL3_ttf REQUIRED CONFIG)
  message(STATUS "SDL3       : ${SDL3_VERSION}  (${SDL3_DIR})")
  message(STATUS "SDL3_ttf   : ${SDL3_ttf_VERSION}  (${SDL3_ttf_DIR})")
endif()

# ---------------------------------------------------------------------------
# The application
# ---------------------------------------------------------------------------
add_executable(OpenBoard
    # Main File
    src/main.cpp

    # --- OpenBoard ---
    src/app/app.cpp
    src/app/canvas_input.cpp
    src/app/canvas_render.cpp
    src/app/document.cpp
    src/app/fonts.cpp
    src/app/fs.cpp
    src/app/icons.cpp
    src/app/json.cpp
    src/app/model.cpp
    src/app/textlayout.cpp
    src/app/theme.cpp

    # --- FrameworkSDL modules ---
    src/framework/VertexDraw.c
    src/framework/window.cpp

    # --- Dear ImGui Core Files ---
    libuarys/ImGUI/imgui/imgui.cpp
    libuarys/ImGUI/imgui/imgui_draw.cpp
    libuarys/ImGUI/imgui/imgui_tables.cpp
    libuarys/ImGUI/imgui/imgui_widgets.cpp

    # --- Dear ImGui SDL3 Backends ---
    libuarys/ImGUI/imgui/backends/imgui_impl_sdl3.cpp
    libuarys/ImGUI/imgui/backends/imgui_impl_sdlrenderer3.cpp
)

set_target_properties(OpenBoard PROPERTIES
    C_STANDARD 17
    C_STANDARD_REQUIRED YES
    C_EXTENSIONS NO

    CXX_STANDARD 17
    CXX_STANDARD_REQUIRED YES
    CXX_EXTENSIONS NO

    WIN32_EXECUTABLE TRUE          # no console window on Windows
)

target_include_directories(OpenBoard PRIVATE
    src
    include
    libuarys/ImGUI/imgui
    libuarys/ImGUI/imgui/backends
)

target_link_libraries(OpenBoard PRIVATE SDL3::SDL3 SDL3_ttf::SDL3_ttf)
if(UNIX AND NOT APPLE)
  target_link_libraries(OpenBoard PRIVATE m)
endif()

if(ENABLE_LOGGING)
  target_compile_definitions(OpenBoard PRIVATE ENABLE_LOGGING)
endif()

if(MSVC)
  target_compile_options(OpenBoard PRIVATE /W3 /utf-8)
  target_compile_definitions(OpenBoard PRIVATE _CRT_SECURE_NO_WARNINGS)
else()
  target_compile_options(OpenBoard PRIVATE -Wall -Wextra)
endif()

# The fonts are loaded from "assets" next to the executable
add_custom_command(TARGET OpenBoard POST_BUILD
    COMMAND ${CMAKE_COMMAND} -E copy_directory "${CMAKE_SOURCE_DIR}/assets" "$<TARGET_FILE_DIR:OpenBoard>/assets")

# Windows: put SDL3.dll and SDL3_ttf.dll next to OpenBoard.exe
if(WIN32)
  add_custom_command(TARGET OpenBoard POST_BUILD
      COMMAND ${CMAKE_COMMAND} -E copy_if_different $<TARGET_RUNTIME_DLLS:OpenBoard> "$<TARGET_FILE_DIR:OpenBoard>"
      COMMAND_EXPAND_LISTS)
endif()

install(TARGETS OpenBoard RUNTIME DESTINATION .)
install(DIRECTORY assets DESTINATION .)
