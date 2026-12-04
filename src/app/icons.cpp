/*
 * icons.cpp - Small line icons drawn with the Dear ImGui draw list.
 *
 * Every icon is drawn in a 24 x 24 grid (like Lucide icons) that is scaled
 * to the requested size.
 */

#include "icons.hpp"

#include <cmath>
#include <initializer_list>

#include "theme.hpp"

namespace {

struct Pen {
        ImDrawList* dl;
        ImVec2 c;
        float s;        // pixels per grid unit
        ImU32 col;
        float t;        // stroke thickness

        ImVec2 p(float x, float y) const { return ImVec2(c.x + (x - 12.0f) * s, c.y + (y - 12.0f) * s); }
        void line(float x0, float y0, float x1, float y1) const { dl->AddLine(p(x0, y0), p(x1, y1), col, t); }
        void poly(std::initializer_list<float> xy, bool closed = false) const
        {
                ImVec2 pts[32];
                int n = 0;
                const float* v = xy.begin();
                for (size_t i = 0; i + 1 < xy.size() && n < 32; i += 2) pts[n++] = p(v[i], v[i + 1]);
                dl->AddPolyline(pts, n, col, closed ? ImDrawFlags_Closed : ImDrawFlags_None, t);
        }
        void rect(float x0, float y0, float x1, float y1, float r = 2.0f) const
        {
                dl->AddRect(p(x0, y0), p(x1, y1), col, r * s, 0, t);
        }
        void rect_filled(float x0, float y0, float x1, float y1, float r = 0.0f) const
        {
                dl->AddRectFilled(p(x0, y0), p(x1, y1), col, r * s);
        }
        void circle(float x, float y, float r) const { dl->AddCircle(p(x, y), r * s, col, 0, t); }
        void circle_filled(float x, float y, float r) const { dl->AddCircleFilled(p(x, y), r * s, col); }
        void ellipse(float x, float y, float rx, float ry) const { dl->AddEllipse(p(x, y), ImVec2(rx * s, ry * s), col, 0, 0, t); }
        void arc(float x, float y, float r, float a0, float a1) const
        {
                dl->PathArcTo(p(x, y), r * s, a0, a1, 16);
                dl->PathStroke(col, ImDrawFlags_None, t);
        }
        void dashed_rect(float x0, float y0, float x1, float y1) const
        {
                // corners and dashes, like lucide "group"
                line(x0, y0 + 3, x0, y0); line(x0, y0, x0 + 3, y0);
                line(x1 - 3, y0, x1, y0); line(x1, y0, x1, y0 + 3);
                line(x1, y1 - 3, x1, y1); line(x1, y1, x1 - 3, y1);
                line(x0 + 3, y1, x0, y1); line(x0, y1, x0, y1 - 3);
                float mx = (x0 + x1) / 2, my = (y0 + y1) / 2;
                line(mx - 1.5f, y0, mx + 1.5f, y0); line(mx - 1.5f, y1, mx + 1.5f, y1);
                line(x0, my - 1.5f, x0, my + 1.5f); line(x1, my - 1.5f, x1, my + 1.5f);
        }
};

} // namespace

void draw_icon(ImDrawList* dl, Icon icon, ImVec2 center, float size, ImU32 color)
{
        const float PI = 3.14159265f;
        Pen g{ dl, center, size / 24.0f, color, std::fmax(1.0f, size / 24.0f * 1.8f) };
        switch (icon) {
        case Icon::Select:
                g.poly({ 5, 3, 5, 19, 9.5f, 15, 12.5f, 21, 15, 20, 12, 14, 18, 14 }, true);
                break;
        case Icon::Hand:
                g.poly({ 7, 13, 7, 6.5f });
                g.arc(8.5f, 6.5f, 1.5f, PI, 2 * PI);
                g.poly({ 10, 6.5f, 10, 11, 10, 4.5f });
                g.arc(11.5f, 4.5f, 1.5f, PI, 2 * PI);
                g.poly({ 13, 4.5f, 13, 11, 13, 5.5f });
                g.arc(14.5f, 5.5f, 1.5f, PI, 2 * PI);
                g.poly({ 16, 5.5f, 16, 11, 16, 8 });
                g.arc(17.5f, 8, 1.5f, PI, 2 * PI);
                g.poly({ 19, 8, 19, 14 });
                g.arc(12, 14, 7, 0, PI * 0.75f);
                g.poly({ 7, 13, 4.5f, 10.5f, 3.5f, 12, 7, 18 });
                break;
        case Icon::Card:
                g.rect(3, 4, 21, 20, 2.5f);
                g.line(7, 9, 17, 9);
                g.line(7, 13, 14, 13);
                break;
        case Icon::Group:
                g.dashed_rect(3, 3, 21, 21);
                g.rect(7, 7, 13, 12, 1);
                g.rect(11, 14, 17, 17, 1);
                break;
        case Icon::Rect:
                g.rect(3.5f, 6, 20.5f, 18, 1);
                break;
        case Icon::Ellipse:
                g.circle(12, 12, 8.5f);
                break;
        case Icon::Line:
                g.line(5, 19, 19, 5);
                break;
        case Icon::Plus:
                g.line(5, 12, 19, 12);
                g.line(12, 5, 12, 19);
                break;
        case Icon::Minus:
                g.line(5, 12, 19, 12);
                break;
        case Icon::Fit:
                g.poly({ 3, 8, 3, 3, 8, 3 });
                g.poly({ 16, 3, 21, 3, 21, 8 });
                g.poly({ 21, 16, 21, 21, 16, 21 });
                g.poly({ 8, 21, 3, 21, 3, 16 });
                break;
        case Icon::ResetZoom:
                g.poly({ 3, 8, 3, 3, 8, 3 });
                g.poly({ 21, 16, 21, 21, 16, 21 });
                g.line(8, 9, 8, 16);
                g.line(16, 9, 16, 16);
                g.circle_filled(12, 10.5f, 0.9f);
                g.circle_filled(12, 14.5f, 0.9f);
                break;
        case Icon::Undo:
                g.poly({ 9, 14, 4, 9, 9, 4 });
                g.poly({ 4, 9, 14.5f, 9 });
                g.arc(14.5f, 14.5f, 5.5f, -PI / 2, PI / 2);
                g.line(14.5f, 20, 11, 20);
                break;
        case Icon::Redo:
                g.poly({ 15, 14, 20, 9, 15, 4 });
                g.poly({ 20, 9, 9.5f, 9 });
                g.arc(9.5f, 14.5f, 5.5f, PI / 2, PI * 1.5f);
                g.line(9.5f, 20, 13, 20);
                break;
        case Icon::Grid:
                for (int x = 0; x < 3; x++)
                        for (int y = 0; y < 3; y++) g.circle_filled(6.0f + x * 6.0f, 6.0f + y * 6.0f, 1.4f);
                break;
        case Icon::Help:
                g.circle(12, 12, 9.5f);
                g.arc(12, 9.5f, 2.8f, PI, PI * 2.25f);
                g.line(13.9f, 11.5f, 12, 13.5f);
                g.circle_filled(12, 17, 1.1f);
                break;
        case Icon::Trash:
                g.line(3, 6, 21, 6);
                g.poly({ 19, 6, 18, 20, 6, 20, 5, 6 });
                g.poly({ 8, 6, 8, 4, 16, 4, 16, 6 });
                g.line(10, 11, 10, 16);
                g.line(14, 11, 14, 16);
                break;
        case Icon::Palette:
                g.circle(12, 12, 9.5f);
                g.circle_filled(8, 10, 1.4f);
                g.circle_filled(12, 7.5f, 1.4f);
                g.circle_filled(16, 10, 1.4f);
                g.circle_filled(10, 15.5f, 1.4f);
                break;
        case Icon::ZoomTo:
                g.circle(11, 11, 7);
                g.line(16, 16, 21, 21);
                break;
        case Icon::Pencil:
                g.poly({ 16, 3, 21, 8, 8, 21, 3, 21, 3, 16 }, true);
                g.line(13.5f, 5.5f, 18.5f, 10.5f);
                break;
        case Icon::Folder:
                g.poly({ 3, 18.5f, 3, 5.5f, 9, 5.5f, 11, 8, 21, 8, 21, 18.5f }, true);
                break;
        case Icon::FolderOpen:
                g.poly({ 3, 18.5f, 3, 5.5f, 9, 5.5f, 11, 8, 18, 8, 18, 11 });
                g.poly({ 3, 18.5f, 6.5f, 11, 21.5f, 11, 18, 18.5f }, true);
                break;
        case Icon::File:
                g.poly({ 14, 3, 6, 3, 6, 21, 19, 21, 19, 8, 14, 3 }, true);
                g.poly({ 14, 3, 14, 8, 19, 8 });
                break;
        case Icon::FilePlus:
                g.poly({ 14, 3, 6, 3, 6, 21, 19, 21, 19, 8, 14, 3 }, true);
                g.poly({ 14, 3, 14, 8, 19, 8 });
                g.line(12.5f, 11, 12.5f, 17);
                g.line(9.5f, 14, 15.5f, 14);
                break;
        case Icon::FolderPlus:
                g.poly({ 3, 18.5f, 3, 5.5f, 9, 5.5f, 11, 8, 21, 8, 21, 18.5f }, true);
                g.line(12, 10.5f, 12, 16);
                g.line(9.25f, 13.25f, 14.75f, 13.25f);
                break;
        case Icon::Refresh:
                g.arc(12, 12, 8, -PI * 0.25f, PI * 1.4f);
                g.poly({ 17.5f, 3.5f, 17.7f, 6.6f, 14.6f, 7 });
                break;
        case Icon::ChevronRight:
                g.poly({ 9, 6, 15, 12, 9, 18 });
                break;
        case Icon::ChevronDown:
                g.poly({ 6, 9, 12, 15, 18, 9 });
                break;
        case Icon::Close:
                g.line(6, 6, 18, 18);
                g.line(18, 6, 6, 18);
                break;
        case Icon::Sidebar:
                g.rect(3, 4, 21, 20, 2.5f);
                g.line(9.5f, 4, 9.5f, 20);
                break;
        case Icon::Gear:
                g.circle(12, 12, 3);
                for (int i = 0; i < 8; i++) {
                        float a = i * PI / 4;
                        g.line(12 + std::cos(a) * 6.5f, 12 + std::sin(a) * 6.5f, 12 + std::cos(a) * 9.5f,
                               12 + std::sin(a) * 9.5f);
                }
                g.circle(12, 12, 6.5f);
                break;
        case Icon::Link:
                g.arc(8.5f, 15.5f, 4, PI * 0.25f, PI * 1.25f);
                g.arc(15.5f, 8.5f, 4, PI * 1.25f, PI * 2.25f);
                g.line(9, 15, 15, 9);
                break;
        case Icon::Eye:
                g.ellipse(12, 12, 9.5f, 6);
                g.circle(12, 12, 2.5f);
                break;
        case Icon::Canvas:
                g.rect(3, 3, 21, 21, 2.5f);
                g.rect(6.5f, 7, 12, 11, 1);
                g.rect(12, 14, 17.5f, 17.5f, 1);
                g.line(9.25f, 11, 12, 14);
                break;
        case Icon::Dot:
                g.circle_filled(12, 12, 3.5f);
                break;
        case Icon::Fill:
                g.rect_filled(4, 6, 20, 18, 1.5f);
                break;
        case Icon::ArrowRight:
                g.line(4, 12, 20, 12);
                g.poly({ 14, 6, 20, 12, 14, 18 });
                break;
        case Icon::Copy:
                g.rect(8, 8, 20, 20, 2);
                g.poly({ 4, 16, 4, 4, 16, 4 });
                break;
        }
}

bool icon_button(const char* id, Icon icon, float size, bool active, const char* tooltip, bool enabled)
{
        ImGui::PushID(id);
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float scale = ImGui::GetStyle().FontScaleDpi;
        ImVec2 sz(size, size);
        bool clicked = ImGui::InvisibleButton("##btn", sz) && enabled;
        bool hovered = ImGui::IsItemHovered() && enabled;
        bool held = ImGui::IsItemActive() && enabled;
        ImDrawList* dl = ImGui::GetWindowDrawList();
        if (active || hovered || held) {
                SDL_FColor bg = held ? theme::bg_modifier_active : theme::bg_modifier_hover;
                if (active) bg = theme::rgb(0x8a, 0x5c, 0xf5, hovered ? 0.35f : 0.25f);
                dl->AddRectFilled(pos, ImVec2(pos.x + size, pos.y + size), theme::im(bg), 5.0f * scale);
        }
        SDL_FColor fg = !enabled ? theme::text_faint : (active ? theme::text_accent : (hovered ? theme::text_normal : theme::text_muted));
        draw_icon(dl, icon, ImVec2(pos.x + size * 0.5f, pos.y + size * 0.5f), size * 0.62f, theme::im(fg));
        if (tooltip && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal | ImGuiHoveredFlags_AllowWhenDisabled))
                ImGui::SetTooltip("%s", tooltip);
        ImGui::PopID();
        return clicked;
}
