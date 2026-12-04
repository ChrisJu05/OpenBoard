/*
 * fonts.hpp - Font loading and caching for the canvas text.
 *
 * The font files are read once with SDL_LoadFile. Fonts are opened from
 * memory (TTF_OpenFontIO) for every pixel size and style that the canvas
 * needs while zooming, and kept in a cache. When the cache gets too big it
 * is cleared and the generation counter increases, so that cached text
 * textures know that they have to be recreated.
 */

#ifndef OPENBOARD_FONTS_HEADER_GUARD
#define OPENBOARD_FONTS_HEADER_GUARD

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <map>
#include <string>

// Style bits of a font
enum FontStyle : unsigned {
        FONT_REGULAR = 0,
        FONT_BOLD = 1,
        FONT_ITALIC = 2,
        FONT_MONO = 4,
        FONT_STRIKE = 8,
};

class FontManager {
public:
        bool init(const std::string& assets_dir);
        void shutdown();

        // Font of a style and pixel size (sizes are quantised, see quantize())
        TTF_Font* get(unsigned style, int pixel_size);

        // Font for measuring text at layout time (MEASURE_SCALE pixels per canvas unit)
        TTF_Font* measure(unsigned style, float size_units);
        static constexpr float MEASURE_SCALE = 4.0f;

        // Rounds a pixel size to a size from a limited set
        static int quantize(float pixel_size);

        int generation() const { return m_generation; }
        SDL_Renderer* renderer() const { return m_renderer; }
        void set_renderer(SDL_Renderer* r) { m_renderer = r; }

        // Raw font data (used for the Dear ImGui font atlas)
        const void* sans_data() const { return m_sans; }
        size_t sans_size() const { return m_sans_size; }

private:
        void* m_sans = nullptr;
        size_t m_sans_size = 0;
        void* m_mono = nullptr;
        size_t m_mono_size = 0;
        std::map<std::pair<unsigned, int>, TTF_Font*> m_cache;
        int m_generation = 1;
        SDL_Renderer* m_renderer = nullptr;
};

#endif
