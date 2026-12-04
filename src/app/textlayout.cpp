/*
 * textlayout.cpp - Layout of card text (a Markdown subset) for the canvas.
 */

#include "textlayout.hpp"

#include <algorithm>
#include <cctype>
#include <cmath>
#include <cstring>

#include "theme.hpp"

namespace {

struct Span {
        std::string text;
        unsigned style = FONT_REGULAR;
        TextRole role = TextRole::Normal;
        bool code = false;
        bool highlight = false;
};

bool is_word_char(char c)
{
        return std::isalnum((unsigned char)c) || (unsigned char)c >= 0x80;
}

/*
 * Splits one line into spans of equal style. Delimiters only start a style
 * if they are closed later on the same line, otherwise they are plain text.
 */
std::vector<Span> parse_inline(const std::string& s, unsigned base_style, TextRole base_role)
{
        std::vector<Span> out;
        Span cur;
        cur.style = base_style;
        cur.role = base_role;
        bool bold = false, italic = false, strike = false, mark = false;
        char italic_char = 0;
        std::string bold_delim;

        auto flush = [&]() {
                if (!cur.text.empty()) out.push_back(cur);
                cur.text.clear();
                cur.style = base_style | (bold ? (unsigned)FONT_BOLD : 0u) | (italic ? (unsigned)FONT_ITALIC : 0u) | (strike ? (unsigned)FONT_STRIKE : 0u);
                cur.role = base_role;
                cur.code = false;
                cur.highlight = mark;
        };
        auto starts = [&](size_t i, const char* d) { return s.compare(i, strlen(d), d) == 0; };
        auto closes_later = [&](size_t from, const std::string& d) { return s.find(d, from) != std::string::npos; };

        size_t i = 0;
        while (i < s.size()) {
                char c = s[i];
                if (c == '\\' && i + 1 < s.size() && std::ispunct((unsigned char)s[i + 1])) {
                        cur.text += s[i + 1];
                        i += 2;
                        continue;
                }
                if (c == '`') {
                        size_t end = s.find('`', i + 1);
                        if (end != std::string::npos && end > i + 1) {
                                flush();
                                Span code;
                                code.text = s.substr(i + 1, end - i - 1);
                                code.style = FONT_MONO;
                                code.role = TextRole::Code;
                                code.code = true;
                                out.push_back(code);
                                i = end + 1;
                                continue;
                        }
                }
                if (starts(i, "[[")) {
                        size_t end = s.find("]]", i + 2);
                        if (end != std::string::npos) {
                                std::string inner = s.substr(i + 2, end - i - 2);
                                size_t bar = inner.find('|');
                                flush();
                                Span link = cur;
                                link.text = bar != std::string::npos ? inner.substr(bar + 1) : inner;
                                link.role = TextRole::Accent;
                                if (!link.text.empty()) out.push_back(link);
                                i = end + 2;
                                continue;
                        }
                }
                if (c == '[') {
                        size_t close = s.find("](", i + 1);
                        size_t end = close != std::string::npos ? s.find(')', close + 2) : std::string::npos;
                        if (close != std::string::npos && end != std::string::npos) {
                                flush();
                                Span link = cur;
                                link.text = s.substr(i + 1, close - i - 1);
                                link.role = TextRole::Accent;
                                if (!link.text.empty()) out.push_back(link);
                                i = end + 1;
                                continue;
                        }
                }
                if (starts(i, "**") || starts(i, "__")) {
                        std::string d = s.substr(i, 2);
                        if (bold && d == bold_delim) {
                                flush();
                                bold = false;
                                flush();
                                i += 2;
                                continue;
                        }
                        if (!bold && closes_later(i + 2, d) && i + 2 < s.size() && s[i + 2] != ' ') {
                                flush();
                                bold = true;
                                bold_delim = d;
                                flush();
                                i += 2;
                                continue;
                        }
                }
                if (starts(i, "~~")) {
                        if (strike || closes_later(i + 2, "~~")) {
                                flush();
                                strike = !strike;
                                flush();
                                i += 2;
                                continue;
                        }
                }
                if (starts(i, "==")) {
                        if (mark || closes_later(i + 2, "==")) {
                                flush();
                                mark = !mark;
                                flush();
                                i += 2;
                                continue;
                        }
                }
                if (c == '*' || c == '_') {
                        bool prev_word = i > 0 && is_word_char(s[i - 1]);
                        bool next_word = i + 1 < s.size() && is_word_char(s[i + 1]);
                        if (italic && c == italic_char && (c == '*' || !next_word)) {
                                flush();
                                italic = false;
                                flush();
                                i++;
                                continue;
                        }
                        if (!italic && i + 1 < s.size() && s[i + 1] != ' ' && (c == '*' || !prev_word) &&
                            closes_later(i + 1, std::string(1, c))) {
                                flush();
                                italic = true;
                                italic_char = c;
                                flush();
                                i++;
                                continue;
                        }
                }
                cur.text += c;
                i++;
        }
        flush();
        return out;
}

struct Builder {
        FontManager& fm;
        float max_w;
        std::vector<TextFrag>& frags;
        std::vector<TextDeco>& decos;
        float y = 0;
        float content_w = 0;

        float measure(unsigned style, float size, const char* text, size_t len)
        {
                if (!len) return 0;
                TTF_Font* f = fm.measure(style & ~FONT_ITALIC, size);
                int w = 0, h = 0;
                if (!f || !TTF_GetStringSize(f, text, len, &w, &h)) return (float)len * size * 0.5f;
                return (float)w / FontManager::MEASURE_SCALE;
        }

        // Number of bytes of text that fit into width (at least one character)
        size_t fit(unsigned style, float size, const std::string& text, float width)
        {
                TTF_Font* f = fm.measure(style & ~FONT_ITALIC, size);
                int w = 0;
                size_t len = 0;
                if (f) TTF_MeasureString(f, text.c_str(), text.size(), (int)(width * FontManager::MEASURE_SCALE), &w, &len);
                if (len == 0) {
                        // one UTF-8 character
                        len = 1;
                        while (len < text.size() && ((unsigned char)text[len] & 0xC0) == 0x80) len++;
                }
                return len;
        }

        /*
         * Lays out spans on lines starting at x = indent, wrapping at max_w
         * back to wrap_indent. Returns the height used.
         */
        void flow(const std::vector<Span>& spans, float size, float indent, float wrap_indent, bool wrap = true)
        {
                float lh = size * theme::line_height;
                float x = indent;

                auto new_line = [&]() {
                        y += lh;
                        x = wrap_indent;
                };

                for (const Span& sp : spans) {
                        float span_size = sp.code ? size * 0.9f : size;
                        TextFrag* cur = nullptr;
                        size_t span_first = frags.size();
                        size_t i = 0;
                        const std::string& t = sp.text;
                        while (i < t.size()) {
                                // token: a word and the spaces after it
                                size_t word_end = i;
                                while (word_end < t.size() && t[word_end] != ' ') word_end++;
                                size_t tok_end = word_end;
                                while (tok_end < t.size() && t[tok_end] == ' ') tok_end++;

                                std::string word = t.substr(i, word_end - i);
                                float ww = measure(sp.style, span_size, t.c_str() + i, word_end - i);
                                float tw = measure(sp.style, span_size, t.c_str() + i, tok_end - i);

                                if (wrap && x + ww > max_w && x > wrap_indent + 0.5f) {
                                        new_line();
                                        cur = nullptr;
                                }
                                // A word longer than a line is broken anywhere
                                if (wrap && ww > max_w - wrap_indent && !word.empty()) {
                                        size_t n = fit(sp.style, span_size, word, std::max(1.0f, max_w - x));
                                        if (n < word.size()) {
                                                tok_end = i + n;
                                                tw = ww = measure(sp.style, span_size, t.c_str() + i, n);
                                        }
                                }

                                if (!cur) {
                                        TextFrag f;
                                        f.style = sp.style;
                                        f.size = span_size;
                                        f.x = x;
                                        f.y = y;
                                        f.line_h = lh;
                                        f.role = sp.role;
                                        frags.push_back(f);
                                        cur = &frags.back();
                                }
                                cur->text.append(t, i, tok_end - i);
                                cur->w += tw;
                                content_w = std::max(content_w, x + ww);
                                x += tw;
                                i = tok_end;

                                if (wrap && x > max_w && i < t.size()) {
                                        new_line();
                                        cur = nullptr;
                                }
                        }
                        // Backgrounds of inline code and highlights
                        if (sp.code || sp.highlight) {
                                for (size_t k = span_first; k < frags.size(); k++) {
                                        const TextFrag& f = frags[k];
                                        TextDeco d;
                                        d.kind = sp.code ? DecoKind::InlineCode : DecoKind::Highlight;
                                        d.x = f.x - 2;
                                        d.y = f.y + (lh - size * 1.3f) / 2;
                                        d.w = f.w + 4;
                                        d.h = size * 1.3f;
                                        decos.push_back(d);
                                }
                        }
                }
                y += lh;
        }
};

int leading_spaces(const std::string& s, size_t& pos)
{
        int n = 0;
        pos = 0;
        while (pos < s.size() && (s[pos] == ' ' || s[pos] == '\t')) {
                n += s[pos] == '\t' ? 4 : 1;
                pos++;
        }
        return n;
}

bool is_rule(const std::string& s)
{
        char ch = 0;
        int count = 0;
        for (char c : s) {
                if (c == ' ') continue;
                if (c != '-' && c != '*' && c != '_') return false;
                if (ch && c != ch) return false;
                ch = c;
                count++;
        }
        return count >= 3;
}

} // namespace

SDL_FColor text_role_color(TextRole role, SDL_FColor normal)
{
        switch (role) {
        case TextRole::Muted: return theme::text_muted;
        case TextRole::Faint: return theme::text_faint;
        case TextRole::Accent: return theme::text_accent;
        case TextRole::Code: return theme::rgb(0xe0, 0xa0, 0x80);
        case TextRole::Heading: return normal;
        default: return normal;
        }
}

TextLayout::~TextLayout()
{
        release_texts();
}

void TextLayout::release_texts()
{
        for (auto& f : m_frags) {
                if (f.ptr_tex) SDL_DestroyTexture(f.ptr_tex);
                f.ptr_tex = nullptr;
                f.tex_px = 0;
        }
}

bool TextLayout::update(FontManager& fm, const std::string& text, float width, bool markdown, float base_size)
{
        if (text == m_text && std::fabs(width - m_width) < 0.01f && markdown == m_markdown && base_size == m_base &&
            m_width >= 0)
                return false;

        release_texts();
        m_frags.clear();
        m_decos.clear();
        m_text = text;
        m_width = width;
        m_markdown = markdown;
        m_base = base_size;

        Builder b{ fm, std::max(width, 8.0f), m_frags, m_decos };
        const float base = base_size;

        // Split into lines (Obsidian shows single line breaks as breaks)
        std::vector<std::string> lines;
        {
                size_t start = 0;
                for (size_t i = 0; i <= text.size(); i++) {
                        if (i == text.size() || text[i] == '\n') {
                                std::string l = text.substr(start, i - start);
                                if (!l.empty() && l.back() == '\r') l.pop_back();
                                lines.push_back(l);
                                start = i + 1;
                        }
                }
        }

        if (!markdown) {
                for (const auto& l : lines) {
                        Span sp;
                        sp.text = l;
                        b.flow({ sp }, base, 0, 0);
                }
                m_height = b.y;
                m_content_w = b.content_w;
                return true;
        }

        // Remove empty lines at the start and end
        while (!lines.empty() && lines.back().find_first_not_of(" \t") == std::string::npos) lines.pop_back();
        size_t first = 0;
        while (first < lines.size() && lines[first].find_first_not_of(" \t") == std::string::npos) first++;

        static const float heading_scale[6] = { 1.802f, 1.602f, 1.424f, 1.266f, 1.125f, 1.0f };
        bool in_code = false;
        float code_start = 0;
        bool first_block = true;

        for (size_t li = first; li < lines.size(); li++) {
                const std::string& line = lines[li];
                size_t pos;
                int spaces = leading_spaces(line, pos);
                std::string body = line.substr(pos);

                // Fenced code blocks
                if (body.compare(0, 3, "```") == 0 || body.compare(0, 3, "~~~") == 0) {
                        if (!in_code) {
                                in_code = true;
                                if (!first_block) b.y += base * 0.3f;
                                code_start = b.y;
                                b.y += base * 0.4f;
                        } else {
                                in_code = false;
                                b.y += base * 0.4f;
                                m_decos.push_back({ DecoKind::CodeBlock, -6, code_start, b.max_w + 12, b.y - code_start });
                                b.y += base * 0.3f;
                        }
                        first_block = false;
                        continue;
                }
                if (in_code) {
                        Span sp;
                        sp.text = line;
                        sp.style = FONT_MONO;
                        sp.role = TextRole::Code;
                        b.flow({ sp }, base * 0.9f, 4, 4);
                        continue;
                }

                // Empty line: paragraph gap
                if (body.empty()) {
                        b.y += base * 0.6f;
                        continue;
                }

                // Headings
                int level = 0;
                while (level < (int)body.size() && level < 7 && body[level] == '#') level++;
                if (level >= 1 && level <= 6 && level < (int)body.size() && body[level] == ' ') {
                        float size = base * heading_scale[level - 1];
                        if (!first_block) b.y += size * 0.35f;
                        b.flow(parse_inline(body.substr(level + 1), FONT_BOLD, TextRole::Heading), size, 0, 0);
                        b.y += size * 0.1f;
                        first_block = false;
                        continue;
                }

                // Horizontal rule
                if (is_rule(body) && spaces < 4) {
                        b.y += base * 0.5f;
                        m_decos.push_back({ DecoKind::Rule, 0, b.y, b.max_w, 1.5f });
                        b.y += base * 0.7f;
                        first_block = false;
                        continue;
                }

                // Block quote
                if (body[0] == '>') {
                        size_t k = 1;
                        if (k < body.size() && body[k] == ' ') k++;
                        float top = b.y;
                        b.flow(parse_inline(body.substr(k), FONT_REGULAR, TextRole::Muted), base, 18, 18);
                        m_decos.push_back({ DecoKind::QuoteBar, 2, top, 3, b.y - top });
                        first_block = false;
                        continue;
                }

                // Lists
                float indent = (float)(spaces / 2) * 22.0f;
                if (body.size() >= 2 && (body[0] == '-' || body[0] == '*' || body[0] == '+') && body[1] == ' ') {
                        std::string rest = body.substr(2);
                        float lh = base * theme::line_height;
                        if (rest.size() >= 3 && rest[0] == '[' && rest[2] == ']' &&
                            (rest[1] == ' ' || rest[1] == 'x' || rest[1] == 'X') && (rest.size() == 3 || rest[3] == ' ')) {
                                bool done = rest[1] != ' ';
                                float box = base * 0.85f;
                                m_decos.push_back({ done ? DecoKind::CheckboxChecked : DecoKind::Checkbox, indent + 2,
                                                    b.y + (lh - box) / 2, box, box });
                                std::string txt = rest.size() > 4 ? rest.substr(4) : "";
                                b.flow(parse_inline(txt, done ? FONT_STRIKE : FONT_REGULAR,
                                                    done ? TextRole::Muted : TextRole::Normal),
                                       base, indent + 26, indent + 26);
                        } else {
                                m_decos.push_back({ DecoKind::Bullet, indent + 8, b.y + lh / 2, base * 0.16f, 0 });
                                b.flow(parse_inline(rest, FONT_REGULAR, TextRole::Normal), base, indent + 22, indent + 22);
                        }
                        first_block = false;
                        continue;
                }
                {
                        size_t k = 0;
                        while (k < body.size() && std::isdigit((unsigned char)body[k])) k++;
                        if (k > 0 && k < 10 && k + 1 < body.size() && (body[k] == '.' || body[k] == ')') && body[k + 1] == ' ') {
                                std::vector<Span> spans;
                                Span num;
                                num.text = body.substr(0, k + 1) + " ";
                                num.role = TextRole::Muted;
                                spans.push_back(num);
                                auto rest = parse_inline(body.substr(k + 2), FONT_REGULAR, TextRole::Normal);
                                spans.insert(spans.end(), rest.begin(), rest.end());
                                b.flow(spans, base, indent + 4, indent + 26);
                                first_block = false;
                                continue;
                        }
                }

                // Paragraph line
                b.flow(parse_inline(body, FONT_REGULAR, TextRole::Normal), base, 0, 0);
                first_block = false;
        }
        if (in_code) {
                b.y += base * 0.4f;
                m_decos.push_back({ DecoKind::CodeBlock, -6, code_start, b.max_w + 12, b.y - code_start });
        }

        m_height = b.y;
        m_content_w = b.content_w;
        return true;
}

/*
 * The text of a fragment is rendered with TTF_RenderText_Blended into a
 * texture that is kept until the pixel size changes. (The TTF_Text renderer
 * engine places the glyphs of the synthetic bold and italic styles wrongly,
 * the surface renderer does not.)
 */
static void render_frag(FontManager& fm, SDL_Renderer* renderer, TextFrag& f, TTF_Font* font, int px)
{
        // Trailing spaces are not drawn
        size_t len = f.text.size();
        while (len && f.text[len - 1] == ' ') len--;

        // Advance in pixels at this size. Hinting rounds the glyph advances, so
        // it differs a little from the width measured for the layout.
        TTF_Font* upright = fm.get(f.style & ~FONT_ITALIC, px);
        int aw = 0, h = 0, sw1 = 0, sw2 = 0;
        if (upright) {
                TTF_GetStringSize(upright, f.text.c_str(), len, &aw, &h);
                TTF_GetStringSize(upright, "x x", 3, &sw1, &h);
                TTF_GetStringSize(upright, "xx", 2, &sw2, &h);
        }
        f.adv_px = (float)aw + (float)(f.text.size() - len) * (float)std::max(0, sw1 - sw2);
        if (!len) return;

        // A line wider than the largest texture is rendered smaller and stretched
        TTF_Font* render_font = font;
        float stretch = 1.0f;
        int max_tex = (int)SDL_GetNumberProperty(SDL_GetRendererProperties(renderer),
                                                 SDL_PROP_RENDERER_MAX_TEXTURE_SIZE_NUMBER, 8192);
        int text_w = 0;
        if (max_tex > 0 && TTF_GetStringSize(font, f.text.c_str(), len, &text_w, &h) && text_w > max_tex - 16) {
                int small_px = std::max(4, (int)((float)px * (float)(max_tex - 16) / (float)text_w) - 1);
                TTF_Font* small = fm.get(f.style, small_px);
                if (small) {
                        render_font = small;
                        stretch = (float)px / (float)small_px;
                }
        }

        SDL_Surface* surf = TTF_RenderText_Blended(render_font, f.text.c_str(), len, SDL_Color{ 255, 255, 255, 255 });
        if (!surf) return;
        f.ptr_tex = SDL_CreateTextureFromSurface(renderer, surf);
        f.tex_w = (float)surf->w * stretch;
        f.tex_h = (float)surf->h * stretch;
        SDL_DestroySurface(surf);
        if (!f.ptr_tex) return;
        SDL_SetTextureBlendMode(f.ptr_tex, SDL_BLENDMODE_BLEND);
        SDL_SetTextureScaleMode(f.ptr_tex, stretch == 1.0f ? SDL_SCALEMODE_NEAREST : SDL_SCALEMODE_LINEAR);
}

void TextLayout::draw_text(FontManager& fm, float ox, float oy, float scale, SDL_FColor normal, float alpha)
{
        SDL_Renderer* renderer = fm.renderer();
        if (!renderer) return;
        int gen = fm.generation();
        // Pixel end of the previous fragment on the same line: a fragment never
        // starts before it, so the spaces between differently styled runs stay.
        float line_y = -1e30f, line_end = -1e30f;
        for (auto& f : m_frags) {
                if (f.text.empty()) continue;
                int px = FontManager::quantize(f.size * scale);
                TTF_Font* font = fm.get(f.style, px);
                if (!font) continue;

                if (!f.ptr_tex || f.tex_px != px || f.tex_gen != gen) {
                        if (f.ptr_tex) SDL_DestroyTexture(f.ptr_tex);
                        f.ptr_tex = nullptr;
                        f.tex_px = px;
                        f.tex_gen = gen;
                        render_frag(fm, renderer, f, font, px);
                }

                float x = std::round(ox + f.x * scale);
                float line = oy + f.y * scale;
                if (std::fabs(line - line_y) < 0.5f) x = std::max(x, line_end);
                line_y = line;
                line_end = x + f.adv_px;
                if (!f.ptr_tex) continue;   // only spaces

                SDL_FColor c = text_role_color(f.role, normal);
                SDL_SetTextureColorModFloat(f.ptr_tex, c.r, c.g, c.b);
                SDL_SetTextureAlphaModFloat(f.ptr_tex, c.a * alpha);
                float y = std::round(line + (f.line_h * scale - f.tex_h) * 0.5f);
                SDL_FRect dst{ x, y, f.tex_w, f.tex_h };
                SDL_RenderTexture(renderer, f.ptr_tex, nullptr, &dst);
        }
}
