/*
 * theme.hpp - Colours and sizes of the OpenBoard look (modelled after the
 * default dark theme of Obsidian).
 */

#ifndef OPENBOARD_THEME_HEADER_GUARD
#define OPENBOARD_THEME_HEADER_GUARD

#include <SDL3/SDL.h>

#include "imgui.h"

namespace theme {

constexpr SDL_FColor rgb(int r, int g, int b, float a = 1.0f)
{
        return SDL_FColor{ r / 255.0f, g / 255.0f, b / 255.0f, a };
}

inline SDL_FColor with_alpha(SDL_FColor c, float a) { c.a = a; return c; }

inline SDL_FColor mix(SDL_FColor a, SDL_FColor b, float t)
{
        return SDL_FColor{ a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, a.a + (b.a - a.a) * t };
}

inline ImU32 im(SDL_FColor c) { return ImGui::ColorConvertFloat4ToU32(ImVec4(c.r, c.g, c.b, c.a)); }
inline ImVec4 im4(SDL_FColor c) { return ImVec4(c.r, c.g, c.b, c.a); }

// Backgrounds
constexpr SDL_FColor bg_primary   = rgb(0x1e, 0x1e, 0x1e);   // canvas, active tab, cards
constexpr SDL_FColor bg_secondary = rgb(0x26, 0x26, 0x26);   // sidebar, tab bar, ribbon
constexpr SDL_FColor bg_modifier_hover = rgb(0xff, 0xff, 0xff, 0.075f);
constexpr SDL_FColor bg_modifier_active = rgb(0xff, 0xff, 0xff, 0.12f);
constexpr SDL_FColor border       = rgb(0x36, 0x36, 0x36);
constexpr SDL_FColor border_strong = rgb(0x4a, 0x4a, 0x4a);

// Text
constexpr SDL_FColor text_normal  = rgb(0xda, 0xda, 0xda);
constexpr SDL_FColor text_muted   = rgb(0xb3, 0xb3, 0xb3);
constexpr SDL_FColor text_faint   = rgb(0x66, 0x66, 0x66);
constexpr SDL_FColor text_accent  = rgb(0xa8, 0x8b, 0xfa);

// Accent (Obsidian purple)
constexpr SDL_FColor accent       = rgb(0x8a, 0x5c, 0xf5);
constexpr SDL_FColor accent_hover = rgb(0xa6, 0x8a, 0xf9);

// Canvas
constexpr SDL_FColor canvas_dot   = rgb(0x3d, 0x3d, 0x3d);
constexpr SDL_FColor card_border  = rgb(0x45, 0x45, 0x45);
constexpr SDL_FColor shape_default = rgb(0xb3, 0xb3, 0xb3);
constexpr SDL_FColor edge_default = rgb(0x8c, 0x8c, 0x8c);
constexpr SDL_FColor selection_fill = rgb(0x8a, 0x5c, 0xf5, 0.10f);
constexpr SDL_FColor code_bg      = rgb(0xff, 0xff, 0xff, 0.06f);
constexpr SDL_FColor highlight_bg = rgb(0xe0, 0xde, 0x71, 0.30f);
constexpr SDL_FColor error        = rgb(0xfb, 0x46, 0x4c);

// Card text sizes in canvas units
constexpr float body_size = 16.0f;
constexpr float line_height = 1.5f;
constexpr float card_pad_x = 20.0f;
constexpr float card_pad_y = 12.0f;
constexpr float card_radius = 8.0f;
constexpr float card_border_width = 2.0f;

// Applies the Obsidian like style to the current ImGui context
void apply_imgui_style(float scale);

} // namespace theme

#endif
