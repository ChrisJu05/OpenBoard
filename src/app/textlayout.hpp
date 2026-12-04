/*
 * textlayout.hpp - Layout of card text (a Markdown subset) for the canvas.
 *
 * The text of a card is laid out once in canvas units, measured with fonts
 * at FontManager::MEASURE_SCALE pixels per unit. When the canvas is drawn,
 * every fragment is drawn with a font of the pixel size of the current zoom
 * at its scaled position, so line breaks do not change while zooming (like
 * in Obsidian, where the canvas is scaled as a whole).
 *
 * Supported Markdown: headings (#..######), bullet lists (-, *, +), task
 * lists (- [ ] / - [x]), numbered lists, block quotes (>), horizontal rules
 * (---), fenced code blocks (```), and inline **bold**, *italic*, ~~strike~~,
 * ==highlight==, `code`, [[wiki links]] and [links](url).
 */

#ifndef OPENBOARD_TEXTLAYOUT_HEADER_GUARD
#define OPENBOARD_TEXTLAYOUT_HEADER_GUARD

#include <SDL3/SDL.h>
#include <SDL3_ttf/SDL_ttf.h>

#include <string>
#include <vector>

#include "fonts.hpp"

enum class TextRole { Normal, Muted, Faint, Accent, Code, Heading };

struct TextFrag {
        std::string text;
        unsigned style = FONT_REGULAR;
        float size = 16.0f;            // font size in canvas units
        float x = 0, y = 0;            // top left of the line box, canvas units
        float w = 0;                   // measured width
        float line_h = 24.0f;          // height of the line box
        TextRole role = TextRole::Normal;

        // Drawing cache
        SDL_Texture* ptr_tex = nullptr;   // the text rendered in white, tinted when drawn
        float tex_w = 0, tex_h = 0;
        float adv_px = 0;                 // drawn advance in pixels, with trailing spaces
        int tex_px = 0;
        int tex_gen = 0;
};

enum class DecoKind { Bullet, Checkbox, CheckboxChecked, QuoteBar, Rule, CodeBlock, InlineCode, Highlight };

struct TextDeco {
        DecoKind kind;
        float x, y, w, h;
};

class TextLayout {
public:
        TextLayout() = default;
        ~TextLayout();
        TextLayout(const TextLayout&) = delete;
        TextLayout& operator=(const TextLayout&) = delete;

        // Rebuilds the layout if text, width or mode changed. Returns true if rebuilt.
        bool update(FontManager& fm, const std::string& text, float width, bool markdown = true,
                    float base_size = 16.0f);

        // Draws decorations (into a VDS batch, done by the caller) and text.
        // ox, oy: texture pixel position of the layout origin, scale: texture pixels per unit.
        void draw_text(FontManager& fm, float ox, float oy, float scale, SDL_FColor normal, float alpha = 1.0f);

        void release_texts();

        const std::vector<TextFrag>& frags() const { return m_frags; }
        const std::vector<TextDeco>& decos() const { return m_decos; }
        float height() const { return m_height; }
        float content_width() const { return m_content_w; }

private:
        std::vector<TextFrag> m_frags;
        std::vector<TextDeco> m_decos;
        float m_height = 0;
        float m_content_w = 0;

        std::string m_text;
        float m_width = -1;
        bool m_markdown = true;
        float m_base = 16.0f;
        int m_gen = 0;
};

// Colour of a text role
SDL_FColor text_role_color(TextRole role, SDL_FColor normal);

#endif
