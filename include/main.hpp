/*
 * main.hpp - OpenBoard (based on the SDL3_Base_Rev5 template of FrameworkSDL)
 *
 * Compared to the template, this header only includes what OpenBoard uses
 * and no POSIX headers (unistd.h, fcntl.h, ...): all file access goes
 * through SDL3, so the code compiles with MSVC, MinGW, GCC and Clang.
 */

#ifndef MAIN_HEADER_GUARD
#define MAIN_HEADER_GUARD

// Include SDL3 Libuarys
#include <SDL3/SDL.h>                   // the core SDL libuary
#include <SDL3_ttf/SDL_ttf.h>           // SDL3 extension for rendering true type fonts (ttf fonts)

// Include Dear ImGUI and its SDL3 backends
#include "imgui.h"
#include "backends/imgui_impl_sdl3.h"
#include "backends/imgui_impl_sdlrenderer3.h"

// Standerd Libuarys needed for the Project
#include <stdlib.h>
#include <stdio.h>
#include <stdbool.h>
#include <string.h>
#include <math.h>

// C++ Compatibilety Start
#ifdef __cplusplus
extern "C" {
#endif

// Only C Headders Here:
#include "app_defaults.h"       // Defaults an Configuration data
#include "VertexDraw.h"         // SDL3 Based vertex optimized Drawing system

// C++ Compatibilety End
#ifdef __cplusplus
}
#endif

// Only C++ Headders Here:
#include "window.hpp"           // Window System

#endif
