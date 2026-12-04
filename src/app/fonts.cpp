/*
 * fonts.cpp - Font loading and caching for the canvas text.
 */

#include "fonts.hpp"

#include <cmath>

#include "fs.hpp"

static const char* SANS_FILE = "font_kit/NotoSans-VariableFont_wdth,wght.ttf";
static const char* MONO_FILE = "font_kit/JetBrainsMono-Bold.ttf";

bool FontManager::init(const std::string& assets_dir)
{
        std::string sans = fs::join(assets_dir, SANS_FILE);
        std::string mono = fs::join(assets_dir, MONO_FILE);
        m_sans = SDL_LoadFile(sans.c_str(), &m_sans_size);
        if (!m_sans) {
                SDL_Log("ERROR: Failed to load font \"%s\": %s", sans.c_str(), SDL_GetError());
                return false;
        }
        m_mono = SDL_LoadFile(mono.c_str(), &m_mono_size);
        if (!m_mono) {
                SDL_Log("Warning: Failed to load font \"%s\", using the sans font for code", mono.c_str());
        }
        return true;
}

void FontManager::shutdown()
{
        for (auto& kv : m_cache) TTF_CloseFont(kv.second);
        m_cache.clear();
        m_generation++;
        SDL_free(m_sans);
        SDL_free(m_mono);
        m_sans = m_mono = nullptr;
}

int FontManager::quantize(float pixel_size)
{
        if (pixel_size < 1.0f) return 1;
        if (pixel_size <= 24.0f) return (int)std::lround(pixel_size);
        // Above 24 px, steps of about 4 percent: the glyphs are placed at exact
        // positions anyway, so a slightly different glyph size is not visible.
        double steps = std::round(std::log(pixel_size / 24.0) / std::log(1.04));
        return (int)std::lround(24.0 * std::pow(1.04, steps));
}

TTF_Font* FontManager::get(unsigned style, int pixel_size)
{
        pixel_size = SDL_clamp(pixel_size, 1, 1000);
        style &= (FONT_BOLD | FONT_ITALIC | FONT_MONO | FONT_STRIKE);
        auto key = std::make_pair(style, pixel_size);
        auto it = m_cache.find(key);
        if (it != m_cache.end()) return it->second;

        // Too many fonts: start over (cached texts notice the new generation)
        if (m_cache.size() > 96) {
                for (auto& kv : m_cache) TTF_CloseFont(kv.second);
                m_cache.clear();
                m_generation++;
        }

        bool mono = (style & FONT_MONO) && m_mono;
        const void* data = mono ? m_mono : m_sans;
        size_t size = mono ? m_mono_size : m_sans_size;
        if (!data) return nullptr;

        SDL_IOStream* io = SDL_IOFromConstMem(data, size);
        TTF_Font* font = io ? TTF_OpenFontIO(io, true, (float)pixel_size) : nullptr;
        if (!font) {
                SDL_Log("ERROR: Failed to open font: %s", SDL_GetError());
                return nullptr;
        }
        // Light hinting keeps the widths nearly proportional to the size, so
        // text measured at one size lines up at every zoom level.
        TTF_SetFontHinting(font, TTF_HINTING_LIGHT);
        int ttf_style = TTF_STYLE_NORMAL;
        if ((style & FONT_BOLD) && !mono) ttf_style |= TTF_STYLE_BOLD;
        if (style & FONT_ITALIC) ttf_style |= TTF_STYLE_ITALIC;
        if (style & FONT_STRIKE) ttf_style |= TTF_STYLE_STRIKETHROUGH;
        TTF_SetFontStyle(font, ttf_style);

        m_cache[key] = font;
        return font;
}

TTF_Font* FontManager::measure(unsigned style, float size_units)
{
        return get(style, (int)std::lround(size_units * MEASURE_SCALE));
}
