/*
 * canvas_render.cpp - Drawing of the canvas into the window texture.
 *
 * Shapes are collected in one VDS batch. Before text is drawn the batch is
 * flushed (one SDL_RenderGeometry call), so text and shapes keep their
 * order: a card that lies on top of another card hides its text.
 */

#include <algorithm>
#include <cmath>

#include "canvas_view.hpp"
#include "fs.hpp"
#include "theme.hpp"

using theme::mix;
using theme::with_alpha;

static const SDL_FColor NO_COLOR = { 0, 0, 0, 0 };

float CanvasView::K() const
{
        return (float)(scale() * m_ppp);
}

float CanvasView::tx(double wx) const
{
        return (float)((m_origin.x + (wx - m_doc->cam.pan_x) * scale()) * m_ppp);
}

float CanvasView::ty(double wy) const
{
        return (float)((m_origin.y + (wy - m_doc->cam.pan_y) * scale()) * m_ppp);
}

void CanvasView::flush()
{
        VDS_system_render(m_vds);
        VDS_batch_clear(m_batch);
}

void CanvasView::draw_text(TextLayout& layout, double wx, double wy, SDL_FColor color, const SDL_Rect* clip)
{
        float k = K();
        float ox = tx(wx), oy = ty(wy);

        // Decorations go into the batch, below the text
        for (const auto& d : layout.decos()) {
                SDL_FRect r = { ox + d.x * k, oy + d.y * k, d.w * k, d.h * k };
                switch (d.kind) {
                case DecoKind::Bullet:
                        VDS_draw_circle_filled(m_batch, SDL_FPoint{ ox + d.x * k, oy + d.y * k }, std::max(d.w * k, 1.0f),
                                               theme::text_muted);
                        break;
                case DecoKind::Checkbox:
                        VDS_draw_round_rect_outline(m_batch, r, 3 * k, std::max(1.5f * k, 1.0f), theme::text_muted);
                        break;
                case DecoKind::CheckboxChecked: {
                        VDS_draw_round_rect_filled(m_batch, r, 3 * k, theme::accent);
                        SDL_FPoint pts[3] = { { r.x + r.w * 0.25f, r.y + r.h * 0.52f },
                                              { r.x + r.w * 0.43f, r.y + r.h * 0.70f },
                                              { r.x + r.w * 0.76f, r.y + r.h * 0.32f } };
                        VDS_draw_polyline(m_batch, pts, 3, std::max(1.8f * k, 1.0f), VDS_CAP_ROUND, theme::rgb(0xff, 0xff, 0xff));
                        break;
                }
                case DecoKind::QuoteBar: VDS_draw_rect_filled(m_batch, r, theme::accent); break;
                case DecoKind::Rule: VDS_draw_rect_filled(m_batch, r, theme::border_strong); break;
                case DecoKind::CodeBlock:
                case DecoKind::InlineCode: VDS_draw_round_rect_filled(m_batch, r, 4 * k, theme::code_bg); break;
                case DecoKind::Highlight: VDS_draw_round_rect_filled(m_batch, r, 2 * k, theme::highlight_bg); break;
                }
        }

        // Too small to read: grey bars instead of glyphs (much faster, too)
        if (theme::body_size * k < 5.0f) {
                for (const auto& f : layout.frags()) {
                        if (f.w <= 0) continue;
                        SDL_FRect r = { ox + f.x * k, oy + (f.y + f.line_h * 0.3f) * k, f.w * k, f.line_h * 0.4f * k };
                        VDS_draw_rect_filled(m_batch, r, with_alpha(text_role_color(f.role, color), 0.25f));
                }
                return;
        }

        flush();
        if (clip) SDL_SetRenderClipRect(m_renderer, clip);
        layout.draw_text(*m_fonts, ox, oy, k, color);
}

/* ------------------------------------------------------------------------
 * Grid
 */
void CanvasView::draw_grid(Document* doc)
{
        (void)doc;
        if (!settings.show_grid) return;
        double s = scale();
        double step = 20.0;
        while (step * s < 14.0) step *= 5.0;
        // Fade the dots in as they get further apart
        float alpha = (float)SDL_clamp((step * s - 14.0) / 10.0, 0.0, 1.0);
        alpha = 0.35f + 0.65f * alpha;

        double wx0, wy0, wx1, wy1;
        to_world(m_origin, wx0, wy0);
        to_world(ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), wx1, wy1);
        double gx0 = std::floor(wx0 / step) * step, gy0 = std::floor(wy0 / step) * step;

        float dot = std::max(1.6f * m_ui_scale * m_ppp, 2.0f);
        SDL_FColor c = with_alpha(theme::canvas_dot, alpha);
        int count = 0;
        for (double gy = gy0; gy <= wy1 && count < 40000; gy += step) {
                for (double gx = gx0; gx <= wx1 && count < 40000; gx += step, count++) {
                        SDL_FRect r = { tx(gx) - dot / 2, ty(gy) - dot / 2, dot, dot };
                        VDS_draw_rect_filled(m_batch, r, c);
                }
        }
}

/* ------------------------------------------------------------------------
 * Cards
 */
static bool is_text_file(const std::string& ext)
{
        return ext == ".md" || ext == ".txt" || ext == ".markdown" || ext == ".csv" || ext == ".json" ||
               ext == ".log" || ext == ".ini" || ext == ".yaml" || ext == ".yml" || ext == ".c" || ext == ".h" ||
               ext == ".cpp" || ext == ".hpp" || ext == ".py";
}

void CanvasView::draw_card(Document* doc, Item& it)
{
        Rect r = it.bounds();
        float k = K();
        SDL_FRect rect = { tx(r.x), ty(r.y), (float)(r.w * k), (float)(r.h * k) };
        float bw = std::max(theme::card_border_width * k, m_ppp * 1.0f);
        float rad = std::min(theme::card_radius * k, std::min(rect.w, rect.h) * 0.5f);
        bool sel = doc->is_selected(it.id);
        bool hover = m_hover.kind != Hit::None && m_hover.id == it.id;
        bool colored = !it.color.empty();
        SDL_FColor c = resolve_color(it.color, theme::card_border);

        SDL_FColor border = colored ? c : theme::card_border;
        if (hover && !sel) border = mix(border, theme::rgb(0xff, 0xff, 0xff), 0.15f);
        if (sel) border = theme::accent;
        SDL_FColor fill = colored ? mix(theme::bg_primary, c, 0.10f) : theme::bg_primary;

        if (sel) {
                float g = 3.0f * m_ppp;
                SDL_FRect glow = { rect.x - g, rect.y - g, rect.w + 2 * g, rect.h + 2 * g };
                VDS_draw_round_rect_filled(m_batch, glow, rad + g, theme::rgb(0x8a, 0x5c, 0xf5, 0.25f));
        }
        VDS_draw_round_rect_filled(m_batch, rect, rad, border);
        SDL_FRect inner = { rect.x + bw, rect.y + bw, rect.w - 2 * bw, rect.h - 2 * bw };
        if (inner.w > 0 && inner.h > 0)
                VDS_draw_round_rect_filled(m_batch, inner, std::max(rad - bw, 0.0f), fill);

        // File cards have their file name above the card
        if (it.kind == ItemKind::File) {
                TextLayout& lbl = doc->layout("label:" + it.id);
                float size = (float)std::max(14.0, 11.0 / scale());
                lbl.update(*m_fonts, fs::file_name(it.text), 1e6f, false, size);
                double ly = r.y - size * theme::line_height - 4.0 / scale();
                draw_text(lbl, r.x + 2, ly, theme::text_muted, nullptr);
        }

        if (it.id == m_edit_id) return;   // the text editor overlay shows the text

        // Visible part of the card, for clipping the text
        float clip_x0 = std::max(inner.x, m_origin.x * m_ppp), clip_y0 = std::max(inner.y, m_origin.y * m_ppp);
        float clip_x1 = std::min(inner.x + inner.w, (m_origin.x + m_size.x) * m_ppp);
        float clip_y1 = std::min(inner.y + inner.h, (m_origin.y + m_size.y) * m_ppp);
        if (clip_x1 <= clip_x0 || clip_y1 <= clip_y0) return;
        SDL_Rect clip = { (int)std::floor(clip_x0), (int)std::floor(clip_y0), (int)std::ceil(clip_x1 - clip_x0),
                          (int)std::ceil(clip_y1 - clip_y0) };

        std::string text;
        bool markdown = true;
        SDL_FColor color = theme::text_normal;
        switch (it.kind) {
        case ItemKind::Text: text = it.text; break;
        case ItemKind::Link:
                text = "### Link\n[" + it.text + "](" + it.text + ")\n\nDouble-click to open in the browser.";
                break;
        case ItemKind::File: {
                std::string ext = fs::extension(it.text);
                if (ext == ".canvas") {
                        text = "### " + fs::stem(it.text) + "\nCanvas\n\nDouble-click to open it in a tab.";
                } else if (is_text_file(ext)) {
                        const std::string* content = m_host.root_dir ? doc->file_text(m_host.root_dir(), it.text) : nullptr;
                        if (content) {
                                text = *content;
                                markdown = ext == ".md" || ext == ".markdown";
                        } else {
                                text = "### " + fs::file_name(it.text) + "\n*File not found*";
                        }
                } else {
                        text = "### " + fs::file_name(it.text) + "\nThis file type cannot be shown.";
                }
                break;
        }
        default: break;
        }

        TextLayout& layout = doc->layout(it.id);
        float width = (float)std::max(10.0, r.w - 2 * theme::card_pad_x);
        layout.update(*m_fonts, text, width, markdown);
        draw_text(layout, r.x + theme::card_pad_x, r.y + theme::card_pad_y, color, &clip);
        SDL_Rect canvas_clip = { (int)(m_origin.x * m_ppp), (int)(m_origin.y * m_ppp), (int)(m_size.x * m_ppp),
                                 (int)(m_size.y * m_ppp) };
        SDL_SetRenderClipRect(m_renderer, &canvas_clip);
}

/* ------------------------------------------------------------------------
 * Groups
 */
Rect CanvasView::group_label_rect(const Item& g)
{
        if (g.text.empty() || !m_doc) return Rect{ g.x, g.y, 0, 0 };
        float size = (float)std::max(18.0, 12.0 / scale());
        TextLayout& lbl = m_doc->layout("group:" + g.id);
        lbl.update(*m_fonts, g.text, 1e6f, false, size);
        double pad = size * 0.45;
        double h = size * theme::line_height;
        double w = lbl.content_width() + 2 * pad;
        return Rect{ g.x, g.y - h - 6.0 / scale(), w, h };
}

void CanvasView::draw_group(Document* doc, Item& it)
{
        Rect r = it.bounds();
        float k = K();
        SDL_FRect rect = { tx(r.x), ty(r.y), (float)(r.w * k), (float)(r.h * k) };
        float bw = std::max(theme::card_border_width * k, m_ppp * 1.0f);
        float rad = std::min(theme::card_radius * k, std::min(rect.w, rect.h) * 0.5f);
        bool sel = doc->is_selected(it.id);
        bool hover = m_hover.id == it.id && m_hover.kind != Hit::None;
        bool colored = !it.color.empty();
        SDL_FColor c = resolve_color(it.color, theme::border_strong);

        VDS_draw_round_rect_filled(m_batch, rect, rad, colored ? with_alpha(c, 0.07f) : theme::rgb(0xff, 0xff, 0xff, 0.025f));
        SDL_FColor border = colored ? c : theme::border_strong;
        if (hover && !sel) border = mix(border, theme::rgb(0xff, 0xff, 0xff), 0.15f);
        if (sel) border = theme::accent;
        VDS_draw_round_rect_outline(m_batch, rect, rad, bw, border);

        if (!it.text.empty()) {
                Rect lr = group_label_rect(it);
                SDL_FRect pill = { tx(lr.x), ty(lr.y), (float)(lr.w * k), (float)(lr.h * k) };
                SDL_FColor bg = colored ? mix(theme::bg_primary, c, 0.30f) : theme::rgb(0x33, 0x33, 0x33);
                if (sel) bg = mix(theme::bg_primary, theme::accent, 0.45f);
                VDS_draw_round_rect_filled(m_batch, pill, std::min(6.0f * m_ppp * m_ui_scale, pill.h / 2), bg);
                TextLayout& lbl = doc->layout("group:" + it.id);
                double pad = (lr.h - lbl.height()) / 2;
                draw_text(lbl, lr.x + (lr.w - lbl.content_width()) / 2, lr.y + pad, theme::text_normal, nullptr);
        }
}

/* ------------------------------------------------------------------------
 * Shapes
 */
static void draw_arrow_head(VDS_shape_batch* b, SDL_FPoint tip, SDL_FPoint dir, float len, float half, SDL_FColor c)
{
        SDL_FPoint n = { -dir.y, dir.x };
        SDL_FPoint base = { tip.x - dir.x * len, tip.y - dir.y * len };
        VDS_draw_triangle(b, tip, SDL_FPoint{ base.x + n.x * half, base.y + n.y * half },
                          SDL_FPoint{ base.x - n.x * half, base.y - n.y * half }, c);
}

void CanvasView::draw_shape(Item& it, bool selected)
{
        float k = K();
        SDL_FColor c = resolve_color(it.color, theme::shape_default);
        bool hover = m_hover.id == it.id && m_hover.kind == Hit::Item;
        if (hover && !selected) c = mix(c, theme::rgb(0xff, 0xff, 0xff), 0.2f);
        float sw = std::max((float)it.stroke * k, m_ppp);

        if (it.kind == ItemKind::Line) {
                SDL_FPoint p0 = { tx(it.x), ty(it.y) }, p1 = { tx(it.x2), ty(it.y2) };
                float dx = p1.x - p0.x, dy = p1.y - p0.y;
                float len = std::sqrt(dx * dx + dy * dy);
                if (len < 0.01f) return;
                SDL_FPoint dir = { dx / len, dy / len };
                float alen = std::max(sw * 3.5f, 10.0f * k), ahalf = alen * 0.5f;
                SDL_FPoint a = p0, b = p1;
                if (it.arrow_start && len > alen) { a.x += dir.x * alen * 0.8f; a.y += dir.y * alen * 0.8f; }
                if (it.arrow_end && len > alen) { b.x -= dir.x * alen * 0.8f; b.y -= dir.y * alen * 0.8f; }
                if (selected) VDS_draw_line(m_batch, a, b, sw + 4 * m_ppp, VDS_CAP_ROUND, theme::rgb(0x8a, 0x5c, 0xf5, 0.35f));
                VDS_draw_line(m_batch, a, b, sw, VDS_CAP_ROUND, c);
                if (it.arrow_end) draw_arrow_head(m_batch, p1, dir, alen, ahalf, c);
                if (it.arrow_start) draw_arrow_head(m_batch, p0, SDL_FPoint{ -dir.x, -dir.y }, alen, ahalf, c);
                return;
        }

        SDL_FRect rect = { tx(it.x), ty(it.y), (float)(it.w * k), (float)(it.h * k) };
        if (it.kind == ItemKind::Rect) {
                if (it.filled) VDS_draw_rect_filled(m_batch, rect, with_alpha(c, 0.30f));
                SDL_FRect o = { rect.x + sw / 2, rect.y + sw / 2, rect.w - sw, rect.h - sw };
                if (o.w > 0 && o.h > 0) VDS_draw_rect_outline(m_batch, o, sw, c);
                else VDS_draw_rect_filled(m_batch, rect, c);
        } else {
                SDL_FPoint center = { rect.x + rect.w / 2, rect.y + rect.h / 2 };
                float rx = rect.w / 2, ry = rect.h / 2;
                if (it.filled) VDS_draw_ellipse_filled(m_batch, center, rx, ry, with_alpha(c, 0.30f));
                if (rx - sw / 2 > 0 && ry - sw / 2 > 0)
                        VDS_draw_ellipse_outline(m_batch, center, rx - sw / 2, ry - sw / 2, sw, c);
        }
}

/* ------------------------------------------------------------------------
 * Edges
 */
static SDL_FPoint side_normal(Side s)
{
        switch (s) {
        case Side::Top: return { 0, -1 };
        case Side::Bottom: return { 0, 1 };
        case Side::Left: return { -1, 0 };
        default: return { 1, 0 };
        }
}

// Cubic bezier between two anchors that leave their cards perpendicular to the side
static void bezier_points(SDL_FPoint p0, SDL_FPoint n0, SDL_FPoint p3, SDL_FPoint n3, std::vector<SDL_FPoint>& pts)
{
        float dx = p3.x - p0.x, dy = p3.y - p0.y;
        float dist = std::sqrt(dx * dx + dy * dy);
        float d = SDL_clamp(dist * 0.45f, 20.0f, 250.0f);
        SDL_FPoint p1 = { p0.x + n0.x * d, p0.y + n0.y * d };
        SDL_FPoint p2 = { p3.x + n3.x * d, p3.y + n3.y * d };
        const int N = 32;
        pts.clear();
        for (int i = 0; i <= N; i++) {
                float t = (float)i / N, u = 1 - t;
                float a = u * u * u, b = 3 * u * u * t, c = 3 * u * t * t, e = t * t * t;
                pts.push_back({ a * p0.x + b * p1.x + c * p2.x + e * p3.x, a * p0.y + b * p1.y + c * p2.y + e * p3.y });
        }
}

void CanvasView::edge_geometry(const Edge& e, std::vector<SDL_FPoint>& pts, bool& ok, SDL_FPoint& tip_to,
                               SDL_FPoint& dir_to, SDL_FPoint& tip_from, SDL_FPoint& dir_from)
{
        ok = false;
        const Item* a = m_doc->canvas.find_item(e.from);
        const Item* b = m_doc->canvas.find_item(e.to);
        if (!a || !b) return;
        Rect ra = a->bounds(), rb = b->bounds();
        Side sa = e.from_side != Side::None ? e.from_side : side_towards(ra, rb);
        Side sb = e.to_side != Side::None ? e.to_side : side_towards(rb, ra);
        double ax, ay, bx, by;
        side_anchor(ra, sa, ax, ay);
        side_anchor(rb, sb, bx, by);
        SDL_FPoint na = side_normal(sa), nb = side_normal(sb);
        SDL_FPoint p0 = { (float)ax, (float)ay }, p3 = { (float)bx, (float)by };
        tip_to = p3;
        dir_to = { -nb.x, -nb.y };
        tip_from = p0;
        dir_from = { -na.x, -na.y };
        const float alen = 13.0f;
        if (e.arrow_to) p3 = { p3.x + nb.x * alen * 0.85f, p3.y + nb.y * alen * 0.85f };
        if (e.arrow_from) p0 = { p0.x + na.x * alen * 0.85f, p0.y + na.y * alen * 0.85f };
        bezier_points(p0, na, p3, nb, pts);
        ok = true;
}

void CanvasView::draw_edge(Document* doc, Edge& e)
{
        std::vector<SDL_FPoint> pts;
        bool ok;
        SDL_FPoint tip_to, dir_to, tip_from, dir_from;
        edge_geometry(e, pts, ok, tip_to, dir_to, tip_from, dir_from);
        if (!ok) return;

        float k = K();
        bool sel = doc->selected_edge == e.id;
        bool hover = m_hover.kind == Hit::Edge && m_hover.id == e.id;
        SDL_FColor c = resolve_color(e.color, theme::edge_default);
        if (hover && !sel) c = mix(c, theme::rgb(0xff, 0xff, 0xff), 0.25f);
        if (sel) c = theme::accent;
        float w = std::max(2.5f * k, 1.5f * m_ppp);

        std::vector<SDL_FPoint> spts;
        spts.reserve(pts.size());
        for (auto& p : pts) spts.push_back({ tx(p.x), ty(p.y) });
        if (sel) VDS_draw_polyline(m_batch, spts.data(), (int)spts.size(), w + 5 * m_ppp, VDS_CAP_ROUND,
                                   theme::rgb(0x8a, 0x5c, 0xf5, 0.3f));
        VDS_draw_polyline(m_batch, spts.data(), (int)spts.size(), w, VDS_CAP_ROUND, c);
        float alen = std::max(13.0f * k, w * 3.0f), ahalf = alen * 0.5f;
        if (e.arrow_to) draw_arrow_head(m_batch, { tx(tip_to.x), ty(tip_to.y) }, dir_to, alen, ahalf, c);
        if (e.arrow_from) draw_arrow_head(m_batch, { tx(tip_from.x), ty(tip_from.y) }, dir_from, alen, ahalf, c);

        if (!e.label.empty()) {
                TextLayout& lbl = doc->layout("edge:" + e.id);
                float size = 14.0f;
                lbl.update(*m_fonts, e.label, 1e6f, false, size);
                SDL_FPoint mid = pts[pts.size() / 2];
                double w_units = lbl.content_width(), h_units = lbl.height();
                double pad = 6.0;
                SDL_FRect bg = { tx(mid.x - w_units / 2 - pad), ty(mid.y - h_units / 2 - pad / 2),
                                 (float)((w_units + 2 * pad) * k), (float)((h_units + pad) * k) };
                VDS_draw_round_rect_filled(m_batch, bg, 5 * k, theme::bg_primary);
                draw_text(lbl, mid.x - w_units / 2, mid.y - h_units / 2, sel ? theme::text_accent : theme::text_muted, nullptr);
        }
}

/* ------------------------------------------------------------------------
 * Selection, handles, previews
 */
void CanvasView::draw_overlays(Document* doc)
{
        float k = K();
        float px = m_ppp * m_ui_scale;   // texture pixels per screen point (with UI scale)
        SDL_FColor accent = theme::accent;

        // Shapes and several selected items: show their bounds
        for (const auto& id : doc->selection) {
                const Item* it = doc->canvas.find_item(id);
                if (!it || it->kind == ItemKind::Line || !it->is_shape()) continue;
                Rect r = it->bounds();
                SDL_FRect rect = { tx(r.x) - 2 * px, ty(r.y) - 2 * px, (float)(r.w * k) + 4 * px, (float)(r.h * k) + 4 * px };
                VDS_draw_rect_outline(m_batch, rect, 1.5f * px, accent);
        }
        if (doc->selection.size() > 1) {
                Rect b = selection_bounds(doc);
                SDL_FRect rect = { tx(b.x) - 6 * px, ty(b.y) - 6 * px, (float)(b.w * k) + 12 * px, (float)(b.h * k) + 12 * px };
                VDS_draw_round_rect_outline(m_batch, rect, 4 * px, 1.2f * px, with_alpha(accent, 0.7f));
        }

        // Resize handles of a single selected item
        if (doc->selection.size() == 1 && m_edit_id.empty() &&
            (m_drag == Drag::None || m_drag == Drag::Resize || m_drag == Drag::LineEnd || m_drag == Drag::Pending)) {
                const Item* it = doc->canvas.find_item(doc->selection[0]);
                if (it) {
                        float hs = 7.0f * px;
                        if (it->kind == ItemKind::Line) {
                                for (int i = 0; i < 2; i++) {
                                        SDL_FPoint p = { tx(i ? it->x2 : it->x), ty(i ? it->y2 : it->y) };
                                        VDS_draw_circle_filled(m_batch, p, hs * 0.75f, accent);
                                        VDS_draw_circle_filled(m_batch, p, hs * 0.75f - 1.5f * px, theme::rgb(0xff, 0xff, 0xff));
                                }
                        } else {
                                Rect r = it->bounds();
                                float x0 = tx(r.x), y0 = ty(r.y), x1 = tx(r.x + r.w), y1 = ty(r.y + r.h);
                                float xs[3] = { x0, (x0 + x1) / 2, x1 }, ys[3] = { y0, (y0 + y1) / 2, y1 };
                                static const int hx[8] = { 0, 1, 2, 2, 2, 1, 0, 0 }, hy[8] = { 0, 0, 0, 1, 2, 2, 2, 1 };
                                for (int i = 0; i < 8; i++) {
                                        // Small cards only get corner handles
                                        if ((i % 2) == 1 && (x1 - x0 < 40 * px || y1 - y0 < 40 * px)) continue;
                                        SDL_FRect hr = { xs[hx[i]] - hs / 2, ys[hy[i]] - hs / 2, hs, hs };
                                        VDS_draw_round_rect_filled(m_batch, hr, 1.5f * px, accent);
                                        SDL_FRect hi = { hr.x + 1.5f * px, hr.y + 1.5f * px, hr.w - 3 * px, hr.h - 3 * px };
                                        VDS_draw_round_rect_filled(m_batch, hi, 1.0f * px, theme::rgb(0xff, 0xff, 0xff));
                                }
                        }
                }
        }

        // Connection anchors of the hovered card
        if (tool == Tool::Select && (m_drag == Drag::None || m_drag == Drag::Connect) && m_edit_id.empty()) {
                std::string id = m_drag == Drag::Connect ? m_connect_to : m_hover.id;
                const Item* it = id.empty() ? nullptr : doc->canvas.find_item(id);
                if (it && it->can_connect()) {
                        Side sides[4] = { Side::Top, Side::Right, Side::Bottom, Side::Left };
                        for (Side s : sides) {
                                double ax, ay;
                                side_anchor(it->bounds(), s, ax, ay);
                                bool hot = (m_hover.kind == Hit::Anchor && m_hover.side == s && m_hover.id == id) ||
                                           (m_drag == Drag::Connect && m_connect_to_side == s);
                                float rr = (hot ? 6.5f : 5.0f) * px;
                                VDS_draw_circle_filled(m_batch, { tx(ax), ty(ay) }, rr, hot ? accent : theme::rgb(0x8c, 0x8c, 0x8c));
                                VDS_draw_circle_filled(m_batch, { tx(ax), ty(ay) }, rr - 1.5f * px, theme::bg_primary);
                        }
                }
        }

        // Marquee
        if (m_drag == Drag::Marquee) {
                float x0 = tx(std::min(m_press_wx, m_cur_wx)), y0 = ty(std::min(m_press_wy, m_cur_wy));
                float x1 = tx(std::max(m_press_wx, m_cur_wx)), y1 = ty(std::max(m_press_wy, m_cur_wy));
                SDL_FRect r = { x0, y0, x1 - x0, y1 - y0 };
                VDS_draw_rect_filled(m_batch, r, theme::selection_fill);
                VDS_draw_rect_outline(m_batch, r, 1.0f * px, with_alpha(accent, 0.8f));
        }

        // Preview of a new item
        if (m_drag == Drag::Create) {
                double x0 = m_press_wx, y0 = m_press_wy, x1 = m_cur_wx, y1 = m_cur_wy;
                Item preview;
                preview.color = "";
                preview.stroke = 2;
                if (m_create_tool == Tool::Line) {
                        preview.kind = ItemKind::Line;
                        preview.x = x0; preview.y = y0; preview.x2 = x1; preview.y2 = y1;
                        draw_shape(preview, false);
                } else {
                        SDL_FRect r = { tx(std::min(x0, x1)), ty(std::min(y0, y1)), (float)(std::fabs(x1 - x0) * k),
                                        (float)(std::fabs(y1 - y0) * k) };
                        if (m_create_tool == Tool::Ellipse) {
                                if (r.w > 1 && r.h > 1)
                                        VDS_draw_ellipse_outline(m_batch, { r.x + r.w / 2, r.y + r.h / 2 }, r.w / 2, r.h / 2,
                                                                 std::max(2 * k, m_ppp), theme::shape_default);
                        } else if (m_create_tool == Tool::Rect) {
                                VDS_draw_rect_outline(m_batch, r, std::max(2 * k, m_ppp), theme::shape_default);
                        } else {
                                VDS_draw_round_rect_filled(m_batch, r, std::min(8 * k, std::min(r.w, r.h) / 2),
                                                           with_alpha(accent, 0.12f));
                                VDS_draw_round_rect_outline(m_batch, r, std::min(8 * k, std::min(r.w, r.h) / 2),
                                                            std::max(2 * k, m_ppp), accent);
                        }
                }
        }

        // Preview of a new connection
        if (m_drag == Drag::Connect) {
                const Item* a = doc->canvas.find_item(m_connect_from);
                if (a) {
                        double ax, ay;
                        side_anchor(a->bounds(), m_connect_side, ax, ay);
                        SDL_FPoint p0 = { (float)ax, (float)ay }, n0 = side_normal(m_connect_side);
                        SDL_FPoint p3 = { (float)m_cur_wx, (float)m_cur_wy };
                        SDL_FPoint n3 = { -n0.x, -n0.y };
                        const Item* b = m_connect_to.empty() ? nullptr : doc->canvas.find_item(m_connect_to);
                        if (b) {
                                double bx, by;
                                side_anchor(b->bounds(), m_connect_to_side, bx, by);
                                p3 = { (float)bx, (float)by };
                                n3 = side_normal(m_connect_to_side);
                        } else {
                                // Point the curve at the mouse
                                float dx = p3.x - p0.x, dy = p3.y - p0.y;
                                float len = std::sqrt(dx * dx + dy * dy);
                                if (len > 0.01f) n3 = { -dx / len, -dy / len };
                        }
                        std::vector<SDL_FPoint> pts;
                        bezier_points(p0, n0, p3, n3, pts);
                        for (auto& p : pts) p = { tx(p.x), ty(p.y) };
                        float w = std::max(2.5f * k, 1.5f * m_ppp);
                        VDS_draw_polyline(m_batch, pts.data(), (int)pts.size(), w, VDS_CAP_ROUND, accent);
                        SDL_FPoint last = pts.back(), prev = pts[pts.size() - 2];
                        float dx = last.x - prev.x, dy = last.y - prev.y, len = std::sqrt(dx * dx + dy * dy);
                        if (len > 0.001f)
                                draw_arrow_head(m_batch, last, { dx / len, dy / len }, std::max(13 * k, w * 3), std::max(13 * k, w * 3) / 2, accent);
                }
        }
}

/* ------------------------------------------------------------------------
 * Frame
 */
void CanvasView::render(Document* doc)
{
        if (!doc || !m_renderer) return;
        m_doc = doc;

        SDL_Rect canvas_clip = { (int)(m_origin.x * m_ppp), (int)(m_origin.y * m_ppp), (int)std::ceil(m_size.x * m_ppp),
                                 (int)std::ceil(m_size.y * m_ppp) };
        SDL_SetRenderClipRect(m_renderer, &canvas_clip);
        SDL_FRect bg = { (float)canvas_clip.x, (float)canvas_clip.y, (float)canvas_clip.w, (float)canvas_clip.h };
        VDS_batch_clear(m_batch);
        VDS_draw_rect_filled(m_batch, bg, theme::bg_primary);
        draw_grid(doc);

        // Visible part of the canvas in world units (with a margin for labels and glows)
        double vx0, vy0, vx1, vy1;
        to_world(m_origin, vx0, vy0);
        to_world(ImVec2(m_origin.x + m_size.x, m_origin.y + m_size.y), vx1, vy1);
        double margin = 60.0 / scale();
        Rect view = { vx0 - margin, vy0 - margin, vx1 - vx0 + 2 * margin, vy1 - vy0 + 2 * margin };

        // Groups are always below everything else
        for (auto& it : doc->canvas.items)
                if (it.kind == ItemKind::Group && it.bounds().intersects(view)) draw_group(doc, it);

        for (auto& e : doc->canvas.edges) draw_edge(doc, e);

        for (auto& it : doc->canvas.items) {
                if (it.kind == ItemKind::Group) continue;
                Rect b = it.bounds();
                if (!b.intersects(view)) continue;
                if (it.is_card()) draw_card(doc, it);
                else draw_shape(it, doc->is_selected(it.id));
        }

        draw_overlays(doc);
        flush();
        SDL_SetRenderClipRect(m_renderer, nullptr);
}
