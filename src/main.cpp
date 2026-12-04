/*
 * OpenBoard - a canvas application in the spirit of Obsidian Canvas.
 *
 * Based on the SDL3_Base_Rev5 template of FrameworkSDL by Christopher Jung.
 * Uses SDL3, SDL3_ttf and Dear ImGui. All file access goes through SDL3, so
 * the application stays platform independent (developed and tested on
 * Linux; Windows and macOS build instructions are in the README).
 *
 * Usage: OpenBoard [folder | file.canvas]
 */

// PLATFORM IDENTIFICATION
// on diffrent platforms diffrent defines will have been set by the compiler
// Platforms: __APPLE__; __linux__; __MINGW32__ / _WIN32 (for windows)

#include "main.hpp"
#include <SDL3/SDL_main.h>      // turns main() into the right entry point on every platform

#include "app/app.hpp"

int main(int argc, char *argv[])
{
        App app;
        bool ok = app.init(argc, argv);
        if (ok) app.run();
        app.shutdown();
        return ok ? 0 : 1;
}
