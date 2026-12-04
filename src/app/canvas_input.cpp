/*
 * canvas_input.cpp - Input handling, commands and Dear ImGui overlays of the
 * canvas view.
 */

#include <algorithm>
#include <cfloat>
#include <cmath>

#include "canvas_view.hpp"
#include "fs.hpp"
#include "icons.hpp"
#include "theme.hpp"

static const double GRID = 20.0;
static const double MIN_ZOOM = 0.05, MAX_ZOOM = 4.0;

/* ------------------------------------------------------------------------
 * Setup
 */
bool CanvasView::init(SDL_Renderer* renderer, FontManager* fonts, CanvasHost host)
{
        m_renderer = renderer;
        m_fonts = fonts;
        m_host = std::move(host);

        // A private vertex system with one layer and one batch, flushed by hand
        m_vds = VDS_system_create(renderer);
        if (!m_vds) return false;
        struct VDS_layer* layer = VDS_layer_create(0);
        m_batch = VDS_batch_create(0, 4096);
        if (!layer || !m_batch) return false;
        VDS_layer_add_batch(layer, m_batch);
        VDS_system_insert_layer(m_vds, layer);
        return true;
}

void CanvasView::shutdown()
{
        if (m_vds) VDS_system_destroy(m_vds);
        m_vds = nullptr;
        m_batch = nullptr;
}

/* ------------------------------------------------------------------------
 * Coordinates
 */
double CanvasView::scale() const
{
        return (m_doc ? m_doc->cam.zoom : 1.0) * m_ui_scale;
}

ImVec2 CanvasView::to_screen(double wx, double wy) const
{
        return ImVec2((float)(m_origin.x + (wx - m_doc->cam.pan_x) * scale()),
                      (float)(m_origin.y + (wy - m_doc->cam.pan_y) * scale()));
}

void CanvasView::to_world(ImVec2 s, double& wx, double& wy) const
{
        wx = m_doc->cam.pan_x + (s.x - m_origin.x) / scale();
        wy = m_doc->cam.pan_y + (s.y - m_origin.y) / scale();
}

bool CanvasView::snapping() const
{
        // Alt turns snapping off while it is held
        return settings.snap_to_grid && !ImGui::GetIO().KeyAlt;
}

double CanvasView::snap(double v) const
{
        return snapping() ? std::round(v / GRID) * GRID : std::round(v);
}

Rect CanvasView::selection_bounds(Document* doc) const
{
        bool first = true;
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        for (const auto& id : doc->selection) {
                const Item* it = doc->canvas.find_item(id);
                if (!it) continue;
                Rect r = it->bounds();
                if (first) { x0 = r.x; y0 = r.y; x1 = r.x + r.w; y1 = r.y + r.h; first = false; }
                x0 = std::min(x0, r.x); y0 = std::min(y0, r.y);
                x1 = std::max(x1, r.x + r.w); y1 = std::max(y1, r.y + r.h);
        }
        return Rect{ x0, y0, x1 - x0, y1 - y0 };
}

/* ------------------------------------------------------------------------
 * Hit testing
 */
static double dist_to_segment(double px, double py, double ax, double ay, double bx, double by)
{
        double dx = bx - ax, dy = by - ay;
        double len2 = dx * dx + dy * dy;
        double t = len2 > 0 ? SDL_clamp(((px - ax) * dx + (py - ay) * dy) / len2, 0.0, 1.0) : 0.0;
        double cx = ax + dx * t - px, cy = ay + dy * t - py;
        return std::sqrt(cx * cx + cy * cy);
}

bool CanvasView::hit_item(const Item& it, double wx, double wy, double tol) const
{
        switch (it.kind) {
        case ItemKind::Line:
                return dist_to_segment(wx, wy, it.x, it.y, it.x2, it.y2) <= tol + it.stroke / 2;
        case ItemKind::Rect: {
                Rect outer = { it.x - tol, it.y - tol, it.w + 2 * tol, it.h + 2 * tol };
                if (!outer.contains(wx, wy)) return false;
                if (it.filled) return true;
                double t = tol + it.stroke;
                Rect inner = { it.x + t, it.y + t, it.w - 2 * t, it.h - 2 * t };
                return inner.w <= 0 || inner.h <= 0 || !inner.contains(wx, wy);
        }
        case ItemKind::Ellipse: {
                double rx = it.w / 2, ry = it.h / 2;
                double dx = wx - (it.x + rx), dy = wy - (it.y + ry);
                double d = std::sqrt((dx * dx) / (rx * rx) + (dy * dy) / (ry * ry));
                if (it.filled) return d <= 1.0 + tol / std::min(rx, ry);
                return std::fabs(d - 1.0) * std::min(rx, ry) <= tol + it.stroke;
        }
        default:
                return it.bounds().contains(wx, wy);
        }
}

CanvasView::Hit CanvasView::hit_test(double wx, double wy)
{
        Hit h;
        Document* doc = m_doc;
        double s = scale();
        double tol = 6.0 / s;
        ImVec2 mp = to_screen(wx, wy);

        // 1. Handles of a single selected item
        if (doc->selection.size() == 1 && m_edit_id.empty() && tool == Tool::Select) {
                const Item* it = doc->canvas.find_item(doc->selection[0]);
                if (it && it->kind == ItemKind::Line) {
                        for (int i = 0; i < 2; i++) {
                                ImVec2 p = to_screen(i ? it->x2 : it->x, i ? it->y2 : it->y);
                                if (std::hypot(p.x - mp.x, p.y - mp.y) <= 9.0f * m_ui_scale) {
                                        h.kind = Hit::Handle;
                                        h.id = it->id;
                                        h.handle = 8 + i;
                                        return h;
                                }
                        }
                } else if (it) {
                        Rect r = it->bounds();
                        ImVec2 a = to_screen(r.x, r.y), b = to_screen(r.x + r.w, r.y + r.h);
                        float xs[3] = { a.x, (a.x + b.x) / 2, b.x }, ys[3] = { a.y, (a.y + b.y) / 2, b.y };
                        static const int hx[8] = { 0, 1, 2, 2, 2, 1, 0, 0 }, hy[8] = { 0, 0, 0, 1, 2, 2, 2, 1 };
                        for (int i = 0; i < 8; i += 2) {
                                if (std::fabs(xs[hx[i]] - mp.x) <= 7 * m_ui_scale && std::fabs(ys[hy[i]] - mp.y) <= 7 * m_ui_scale) {
                                        h.kind = Hit::Handle;
                                        h.id = it->id;
                                        h.handle = i;
                                        return h;
                                }
                        }
                        if (!it->can_connect()) {
                                for (int i = 1; i < 8; i += 2) {
                                        if (std::fabs(xs[hx[i]] - mp.x) <= 7 * m_ui_scale && std::fabs(ys[hy[i]] - mp.y) <= 7 * m_ui_scale) {
                                                h.kind = Hit::Handle;
                                                h.id = it->id;
                                                h.handle = i;
                                                return h;
                                        }
                                }
                        }
                }
        }

        // 2. Connection anchors of the hovered or selected card
        if (tool == Tool::Select && m_edit_id.empty()) {
                std::vector<std::string> candidates;
                if (!m_hover.id.empty()) candidates.push_back(m_hover.id);
                for (const auto& id : doc->selection) candidates.push_back(id);
                for (const auto& id : candidates) {
                        const Item* it = doc->canvas.find_item(id);
                        if (!it || !it->can_connect()) continue;
                        Side sides[4] = { Side::Top, Side::Right, Side::Bottom, Side::Left };
                        for (Side sd : sides) {
                                double ax, ay;
                                side_anchor(it->bounds(), sd, ax, ay);
                                ImVec2 p = to_screen(ax, ay);
                                if (std::hypot(p.x - mp.x, p.y - mp.y) <= 9.0f * m_ui_scale) {
                                        h.kind = Hit::Anchor;
                                        h.id = id;
                                        h.side = sd;
                                        return h;
                                }
                        }
                }
        }

        // 3. Dragging the border of the selected card resizes it
        if (doc->selection.size() == 1 && m_edit_id.empty() && tool == Tool::Select) {
                const Item* it = doc->canvas.find_item(doc->selection[0]);
                if (it && it->kind != ItemKind::Line) {
                        Rect r = it->bounds();
                        ImVec2 a = to_screen(r.x, r.y), b = to_screen(r.x + r.w, r.y + r.h);
                        float t = 5.0f * m_ui_scale;
                        if (mp.x >= a.x - t && mp.x <= b.x + t && mp.y >= a.y - t && mp.y <= b.y + t) {
                                bool l = std::fabs(mp.x - a.x) <= t, rr = std::fabs(mp.x - b.x) <= t;
                                bool tp = std::fabs(mp.y - a.y) <= t, bt = std::fabs(mp.y - b.y) <= t;
                                int handle = -1;
                                if (tp && l) handle = 0;
                                else if (tp && rr) handle = 2;
                                else if (bt && rr) handle = 4;
                                else if (bt && l) handle = 6;
                                else if (tp) handle = 1;
                                else if (rr) handle = 3;
                                else if (bt) handle = 5;
                                else if (l) handle = 7;
                                if (handle >= 0) {
                                        h.kind = Hit::Handle;
                                        h.id = it->id;
                                        h.handle = handle;
                                        return h;
                                }
                        }
                }
        }

        // 4. Cards and shapes, top first
        auto& items = doc->canvas.items;
        for (size_t i = items.size(); i-- > 0;) {
                const Item& it = items[i];
                if (it.kind == ItemKind::Group) continue;
                if (hit_item(it, wx, wy, tol)) {
                        h.kind = Hit::Item;
                        h.id = it.id;
                        return h;
                }
        }

        // 5. Edges
        for (size_t i = doc->canvas.edges.size(); i-- > 0;) {
                const Edge& e = doc->canvas.edges[i];
                std::vector<SDL_FPoint> pts;
                bool ok;
                SDL_FPoint a, b, c, d;
                edge_geometry(e, pts, ok, a, b, c, d);
                if (!ok) continue;
                for (size_t k = 1; k < pts.size(); k++) {
                        if (dist_to_segment(wx, wy, pts[k - 1].x, pts[k - 1].y, pts[k].x, pts[k].y) <= tol) {
                                h.kind = Hit::Edge;
                                h.id = e.id;
                                return h;
                        }
                }
        }

        // 6. Groups (labels first, then the smallest group that contains the point)
        const Item* best = nullptr;
        for (size_t i = items.size(); i-- > 0;) {
                const Item& it = items[i];
                if (it.kind != ItemKind::Group) continue;
                if (!it.text.empty() && group_label_rect(it).contains(wx, wy)) {
                        h.kind = Hit::GroupLabel;
                        h.id = it.id;
                        return h;
                }
                if (it.bounds().contains(wx, wy) && (!best || it.w * it.h < best->w * best->h)) best = &it;
        }
        if (best) {
                h.kind = Hit::Item;
                h.id = best->id;
        }
        return h;
}

bool CanvasView::is_busy() const
{
        return is_dragging() || m_anim || !m_edit_id.empty();
}

bool CanvasView::is_dragging() const
{
        return m_drag != Drag::None && m_drag != Drag::Pending;
}

/* ------------------------------------------------------------------------
 * Zoom
 */
static void cam_center(const Camera& c, ImVec2 size, float ui, double& cx, double& cy)
{
        cx = c.pan_x + size.x / 2 / (c.zoom * ui);
        cy = c.pan_y + size.y / 2 / (c.zoom * ui);
}

static Camera cam_from_center(double cx, double cy, double zoom, ImVec2 size, float ui)
{
        Camera c;
        c.zoom = zoom;
        c.pan_x = cx - size.x / 2 / (zoom * ui);
        c.pan_y = cy - size.y / 2 / (zoom * ui);
        return c;
}

void CanvasView::zoom_to_fit(Document* doc, bool selection_only, bool animate)
{
        if (!doc) return;
        m_doc = doc;
        bool first = true;
        double x0 = 0, y0 = 0, x1 = 0, y1 = 0;
        auto add = [&](Rect r) {
                if (first) { x0 = r.x; y0 = r.y; x1 = r.x + r.w; y1 = r.y + r.h; first = false; }
                x0 = std::min(x0, r.x); y0 = std::min(y0, r.y);
                x1 = std::max(x1, r.x + r.w); y1 = std::max(y1, r.y + r.h);
        };
        for (const auto& it : doc->canvas.items) {
                if (selection_only && !doc->is_selected(it.id)) continue;
                add(it.bounds());
                if (it.kind == ItemKind::Group && !it.text.empty()) add(Rect{ it.x, it.y - 40, it.w, 40 });
        }
        Camera target;
        if (first) {
                target = cam_from_center(0, 0, 1.0, m_size, m_ui_scale);
        } else {
                double margin = 40.0;
                double w = x1 - x0 + 2 * margin, h = y1 - y0 + 2 * margin;
                double z = std::min(m_size.x / (w * m_ui_scale), m_size.y / (h * m_ui_scale));
                z = SDL_clamp(z, MIN_ZOOM, 1.0);
                target = cam_from_center((x0 + x1) / 2, (y0 + y1) / 2, z, m_size, m_ui_scale);
        }
        if (animate) {
                m_anim = true;
                m_anim_from = doc->cam;
                m_anim_to = target;
                m_anim_start = SDL_GetTicks();
        } else {
                doc->cam = target;
        }
}

static void zoom_at(Camera& cam, double factor, double ax, double ay)
{
        double z = SDL_clamp(cam.zoom * factor, MIN_ZOOM, MAX_ZOOM);
        double f = cam.zoom / z;
        // keep the world point (ax, ay) at the same place on the screen
        cam.pan_x = ax - (ax - cam.pan_x) * f;
        cam.pan_y = ay - (ay - cam.pan_y) * f;
        cam.zoom = z;
}

void CanvasView::zoom_by(Document* doc, double factor)
{
        if (!doc) return;
        m_doc = doc;
        double cx, cy;
        cam_center(doc->cam, m_size, m_ui_scale, cx, cy);
        Camera target = doc->cam;
        zoom_at(target, factor, cx, cy);
        m_anim = true;
        m_anim_from = doc->cam;
        m_anim_to = target;
        m_anim_start = SDL_GetTicks();
}

void CanvasView::reset_zoom(Document* doc)
{
        if (!doc) return;
        zoom_by(doc, 1.0 / doc->cam.zoom);
}

/* ------------------------------------------------------------------------
 * Commands
 */
void CanvasView::undo(Document* doc)
{
        if (!doc) return;
        stop_interaction();
        if (doc->undo()) doc->prune_selection();
}

void CanvasView::redo(Document* doc)
{
        if (!doc) return;
        stop_interaction();
        if (doc->redo()) doc->prune_selection();
}

void CanvasView::delete_selection(Document* doc)
{
        if (!doc || (doc->selection.empty() && doc->selected_edge.empty())) return;
        doc->checkpoint();
        for (const auto& id : doc->selection) doc->canvas.remove_item(id);
        if (!doc->selected_edge.empty()) doc->canvas.remove_edge(doc->selected_edge);
        doc->clear_selection();
        doc->mark_changed();
}

void CanvasView::copy_selection(Document* doc, bool cut)
{
        if (!doc || doc->selection.empty()) return;
        std::string json = canvas_fragment_to_json(doc->canvas, doc->selection);
        SDL_SetClipboardText(json.c_str());
        if (cut) delete_selection(doc);
}

// Adds the items and edges of a canvas fragment, moved by (dx, dy), with new ids
static std::vector<std::string> insert_fragment(Document* doc, const Canvas& frag, double dx, double dy)
{
        std::vector<std::pair<std::string, std::string>> ids;
        std::vector<std::string> added;
        for (const auto& src : frag.items) {
                Item it = src;
                it.id = doc->canvas.new_id();
                it.move_by(dx, dy);
                ids.emplace_back(src.id, it.id);
                added.push_back(it.id);
                doc->canvas.items.push_back(std::move(it));
        }
        auto map = [&](const std::string& old) -> std::string {
                for (auto& p : ids)
                        if (p.first == old) return p.second;
                return "";
        };
        for (const auto& src : frag.edges) {
                Edge e = src;
                e.from = map(src.from);
                e.to = map(src.to);
                if (e.from.empty() || e.to.empty()) continue;
                e.id = doc->canvas.new_id();
                doc->canvas.edges.push_back(std::move(e));
        }
        return added;
}

void CanvasView::paste(Document* doc)
{
        if (!doc) return;
        m_doc = doc;
        char* clip = SDL_GetClipboardText();
        std::string text = clip ? clip : "";
        SDL_free(clip);
        if (text.empty()) return;

        // Paste position: the mouse if it is over the canvas, else the centre
        ImVec2 mp = ImGui::GetIO().MousePos;
        bool inside = mp.x >= m_origin.x && mp.y >= m_origin.y && mp.x < m_origin.x + m_size.x && mp.y < m_origin.y + m_size.y;
        if (!inside) mp = ImVec2(m_origin.x + m_size.x / 2, m_origin.y + m_size.y / 2);
        double wx, wy;
        to_world(mp, wx, wy);

        Canvas frag;
        if (text[0] == '{' && canvas_from_json(text, frag) && !frag.items.empty()) {
                Rect b;
                bool first = true;
                for (const auto& it : frag.items) {
                        Rect r = it.bounds();
                        if (first) { b = r; first = false; continue; }
                        double x1 = std::max(b.x + b.w, r.x + r.w), y1 = std::max(b.y + b.h, r.y + r.h);
                        b.x = std::min(b.x, r.x); b.y = std::min(b.y, r.y);
                        b.w = x1 - b.x; b.h = y1 - b.y;
                }
                doc->checkpoint();
                double dx = snap(wx - b.w / 2) - b.x, dy = snap(wy - b.h / 2) - b.y;
                auto added = insert_fragment(doc, frag, dx, dy);
                doc->clear_selection();
                for (auto& id : added) doc->add_selected(id);
                doc->mark_changed();
                return;
        }

        // Plain text becomes a new card that fits the text
        doc->checkpoint();
        Item it;
        it.kind = ItemKind::Text;
        it.id = doc->canvas.new_id();
        it.text = text;
        it.w = 400;
        TextLayout probe;
        probe.update(*m_fonts, text, (float)(it.w - 2 * theme::card_pad_x), true);
        it.h = std::round(std::min(800.0, probe.height() + 2.0 * theme::card_pad_y + 4.0));
        it.x = snap(wx - it.w / 2);
        it.y = snap(wy - it.h / 2);
        std::string id = it.id;
        doc->canvas.items.push_back(std::move(it));
        doc->select_only(id);
        doc->mark_changed();
}

void CanvasView::duplicate_selection(Document* doc)
{
        if (!doc || doc->selection.empty()) return;
        Canvas frag;
        if (!canvas_from_json(canvas_fragment_to_json(doc->canvas, doc->selection), frag)) return;
        doc->checkpoint();
        auto added = insert_fragment(doc, frag, 40, 40);
        doc->clear_selection();
        for (auto& id : added) doc->add_selected(id);
        doc->mark_changed();
}

void CanvasView::select_all(Document* doc)
{
        if (!doc) return;
        doc->clear_selection();
        for (const auto& it : doc->canvas.items) doc->selection.push_back(it.id);
}

void CanvasView::bring_to_front(Document* doc, bool front)
{
        if (!doc || doc->selection.empty()) return;
        doc->checkpoint();
        std::vector<Item> sel, rest;
        for (auto& it : doc->canvas.items) (doc->is_selected(it.id) ? sel : rest).push_back(std::move(it));
        doc->canvas.items.clear();
        if (front) {
                for (auto& it : rest) doc->canvas.items.push_back(std::move(it));
                for (auto& it : sel) doc->canvas.items.push_back(std::move(it));
        } else {
                for (auto& it : sel) doc->canvas.items.push_back(std::move(it));
                for (auto& it : rest) doc->canvas.items.push_back(std::move(it));
        }
        doc->mark_changed();
}

void CanvasView::set_color(Document* doc, const std::string& color)
{
        if (!doc) return;
        doc->checkpoint();
        for (const auto& id : doc->selection)
                if (Item* it = doc->canvas.find_item(id)) it->color = color;
        if (Edge* e = doc->canvas.find_edge(doc->selected_edge)) e->color = color;
        doc->mark_changed();
}

void CanvasView::drop_file(Document* doc, const std::string& path, ImVec2 screen)
{
        if (!doc || fs::is_directory(path)) return;
        m_doc = doc;
        std::string root = m_host.root_dir ? m_host.root_dir() : "";
        std::string rel = root.empty() ? "" : fs::relative_to(path, root);
        double wx, wy;
        to_world(screen, wx, wy);

        doc->checkpoint();
        Item it;
        it.kind = ItemKind::File;
        it.id = doc->canvas.new_id();
        it.text = rel.empty() ? fs::normalize(path) : rel;
        std::string ext = fs::extension(path);
        bool text_file = ext == ".md" || ext == ".txt" || ext == ".markdown";
        it.w = 400;
        it.h = text_file ? 400 : 140;
        it.x = snap(wx - it.w / 2);
        it.y = snap(wy - it.h / 2);
        std::string id = it.id;
        doc->canvas.items.push_back(std::move(it));
        doc->select_only(id);
        doc->mark_changed();
}

Item* CanvasView::create_item(Document* doc, Tool kind, double x0, double y0, double x1, double y1, bool clicked)
{
        Item it;
        it.id = doc->canvas.new_id();
        double w = std::fabs(x1 - x0), h = std::fabs(y1 - y0);
        double x = std::min(x0, x1), y = std::min(y0, y1);
        switch (kind) {
        case Tool::Note:
                it.kind = ItemKind::Text;
                if (clicked) { w = 260; h = 60; x = x0; y = y0; }
                w = std::max(w, 60.0); h = std::max(h, 40.0);
                break;
        case Tool::Group:
                it.kind = ItemKind::Group;
                it.text = "Group";
                if (clicked) { w = 400; h = 300; x = x0; y = y0; }
                w = std::max(w, 60.0); h = std::max(h, 40.0);
                break;
        case Tool::Rect:
                it.kind = ItemKind::Rect;
                if (clicked) { w = 160; h = 100; x = x0; y = y0; }
                w = std::max(w, 4.0); h = std::max(h, 4.0);
                break;
        case Tool::Ellipse:
                it.kind = ItemKind::Ellipse;
                if (clicked) { w = 120; h = 120; x = x0; y = y0; }
                w = std::max(w, 4.0); h = std::max(h, 4.0);
                break;
        case Tool::Line:
                it.kind = ItemKind::Line;
                it.x = x0; it.y = y0; it.x2 = x1; it.y2 = y1;
                if (clicked) { it.x2 = x0 + 160; it.y2 = y0; }
                it.arrow_end = false;
                break;
        default:
                return nullptr;
        }
        if (kind != Tool::Line) {
                it.x = x; it.y = y; it.w = w; it.h = h;
        }
        doc->checkpoint();
        // New groups go below everything, so they do not cover the cards in them
        if (it.kind == ItemKind::Group) doc->canvas.items.insert(doc->canvas.items.begin(), it);
        else doc->canvas.items.push_back(it);
        doc->select_only(it.id);
        doc->mark_changed();
        return doc->canvas.find_item(it.id);
}

/* ------------------------------------------------------------------------
 * Editing
 */
void CanvasView::begin_edit(Document* doc, const std::string& id, bool new_item)
{
        Item* it = doc->canvas.find_item(id);
        if (!it || it->kind != ItemKind::Text) return;
        end_edit(doc);
        m_edit_id = id;
        m_edit_buf = it->text;
        m_edit_before = new_item ? std::string() : canvas_to_json(doc->canvas);
        m_edit_focus = 2;
        doc->select_only(id);
}

void CanvasView::end_edit(Document* doc)
{
        if (m_edit_id.empty()) return;
        Item* it = doc ? doc->canvas.find_item(m_edit_id) : nullptr;
        if (it && doc) {
                bool changed = it->text != m_edit_buf;
                it->text = m_edit_buf;
                if (changed) doc->mark_changed();
                // One undo step for the whole edit
                Canvas before;
                if (!m_edit_before.empty() && canvas_from_json(m_edit_before, before)) {
                        const Item* old = before.find_item(m_edit_id);
                        if (!old || old->text != it->text) doc->push_undo(m_edit_before);
                }
        }
        m_edit_id.clear();
        m_edit_buf.clear();
        m_edit_before.clear();
}

void CanvasView::stop_interaction()
{
        end_edit(m_doc);
        if (m_drag != Drag::None && m_doc && m_changed) m_doc->mark_changed();
        m_drag = Drag::None;
        m_anim = false;
        m_label_open = false;
        m_hover = Hit{};
}

static int text_resize_callback(ImGuiInputTextCallbackData* data)
{
        if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                std::string* str = (std::string*)data->UserData;
                str->resize((size_t)data->BufTextLen);
                data->Buf = str->data();
        }
        return 0;
}

static bool input_text_multiline(const char* label, std::string* str, ImVec2 size, ImGuiInputTextFlags flags)
{
        flags |= ImGuiInputTextFlags_CallbackResize;
        return ImGui::InputTextMultiline(label, str->data(), str->capacity() + 1, size, flags, text_resize_callback, str);
}

static bool input_text(const char* label, std::string* str, ImGuiInputTextFlags flags)
{
        flags |= ImGuiInputTextFlags_CallbackResize;
        return ImGui::InputText(label, str->data(), str->capacity() + 1, flags, text_resize_callback, str);
}

void CanvasView::editor_ui(Document* doc)
{
        if (m_edit_id.empty()) return;
        Item* it = doc->canvas.find_item(m_edit_id);
        if (!it) {
                m_edit_id.clear();
                return;
        }
        double s = scale();
        float bw = std::max((float)(theme::card_border_width * s), 1.0f);
        ImVec2 a = to_screen(it->x, it->y), b = to_screen(it->x + it->w, it->y + it->h);
        a.x += bw; a.y += bw; b.x -= bw; b.y -= bw;
        if (b.x - a.x < 4 || b.y - a.y < 4) return;

        SDL_FColor c = resolve_color(it->color, theme::card_border);
        SDL_FColor fill = it->color.empty() ? theme::bg_primary : theme::mix(theme::bg_primary, c, 0.10f);

        ImGui::SetNextWindowPos(a);
        ImGui::SetNextWindowSize(ImVec2(b.x - a.x, b.y - a.y));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, (float)std::max(0.0, (theme::card_radius - theme::card_border_width) * s));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2((float)((theme::card_pad_x - 2) * s), (float)((theme::card_pad_y - 2) * s)));
        ImGui::PushStyleVar(ImGuiStyleVar_ScrollbarSize, 6.0f * m_ui_scale);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::im4(fill));
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ImVec4(0, 0, 0, 0));
        ImGui::Begin("##cv_editor", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoScrollWithMouse);
        ImGui::PushFont(nullptr, (float)(theme::body_size * doc->cam.zoom));
        if (m_edit_focus > 0) {
                ImGui::SetKeyboardFocusHere();
                m_edit_focus--;
        }
        // Escape keeps the text (an ImGui text field would revert it), so it
        // is handled before the field sees it
        bool escape = m_edit_focus == 0 && ImGui::IsKeyPressed(ImGuiKey_Escape, false);
        if (!escape &&
            input_text_multiline("##text", &m_edit_buf, ImVec2(-FLT_MIN, -FLT_MIN), ImGuiInputTextFlags_WordWrap)) {
                it->text = m_edit_buf;
                doc->mark_changed();
        }
        ImGui::PopFont();
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(5);
        if (escape) end_edit(doc);
}

void CanvasView::open_label_editor(Document* doc, const std::string& item, const std::string& edge)
{
        m_label_item = item;
        m_label_edge = edge;
        if (const Item* it = doc->canvas.find_item(item)) m_label_buf = it->text;
        else if (Edge* e = doc->canvas.find_edge(edge)) m_label_buf = e->label;
        else return;
        m_label_open = true;
        ImGui::OpenPopup("##cv_label");
}

void CanvasView::label_ui(Document* doc)
{
        if (!m_label_open) return;
        ImGui::SetNextWindowPos(ImGui::GetIO().MousePos, ImGuiCond_Appearing, ImVec2(0.5f, 1.2f));
        if (ImGui::BeginPopup("##cv_label")) {
                ImGui::TextDisabled(m_label_edge.empty() ? "Group label" : "Connection label");
                if (ImGui::IsWindowAppearing()) ImGui::SetKeyboardFocusHere();
                ImGui::SetNextItemWidth(260 * m_ui_scale);
                bool enter = input_text("##label", &m_label_buf, ImGuiInputTextFlags_EnterReturnsTrue);
                ImGui::SameLine();
                if (ImGui::Button("OK") || enter) {
                        doc->checkpoint();
                        if (Item* it = doc->canvas.find_item(m_label_item)) it->text = m_label_buf;
                        else if (Edge* e = doc->canvas.find_edge(m_label_edge)) e->label = m_label_buf;
                        doc->mark_changed();
                        m_label_open = false;
                        ImGui::CloseCurrentPopup();
                }
                ImGui::EndPopup();
        } else {
                m_label_open = false;
        }
}

/* ------------------------------------------------------------------------
 * Mouse
 */
void CanvasView::take_checkpoint(Document* doc)
{
        if (!m_changed) {
                doc->checkpoint();
                m_changed = true;
        }
        doc->mark_changed();
}

void CanvasView::begin_drag(Document* doc, int button)
{
        ImGuiIO& io = ImGui::GetIO();
        m_press_screen = io.MousePos;
        to_world(io.MousePos, m_press_wx, m_press_wy);
        m_cur_wx = m_press_wx;
        m_cur_wy = m_press_wy;
        m_changed = false;
        m_drag_button = button;
        m_drag_start.clear();
        m_anim = false;

        if (!m_edit_id.empty()) end_edit(doc);

        if (button == 2 || (button == 0 && (tool == Tool::Hand || m_space_pan))) {
                m_drag = Drag::Pan;
                return;
        }

        Hit h = hit_test(m_press_wx, m_press_wy);
        m_press_hit = h;

        if (button == 1) {
                // Right click: select what is under the mouse, then show the menu
                if ((h.kind == Hit::Item || h.kind == Hit::GroupLabel) && !doc->is_selected(h.id)) doc->select_only(h.id);
                else if (h.kind == Hit::Edge) { doc->selection.clear(); doc->selected_edge = h.id; }
                else if (h.kind == Hit::None) doc->clear_selection();
                m_ctx_wx = m_press_wx;
                m_ctx_wy = m_press_wy;
                m_ctx_open = true;
                ImGui::OpenPopup("##cv_ctx");
                m_drag = Drag::None;
                return;
        }

        if (tool == Tool::Note || tool == Tool::Group || tool == Tool::Rect || tool == Tool::Ellipse || tool == Tool::Line) {
                m_drag = Drag::Create;
                m_create_tool = tool;
                m_press_wx = snap(m_press_wx);
                m_press_wy = snap(m_press_wy);
                m_cur_wx = m_press_wx;
                m_cur_wy = m_press_wy;
                return;
        }

        if (ImGui::IsMouseDoubleClicked(0)) {
                m_drag = Drag::None;
                Item* it = (h.kind == Hit::Item || h.kind == Hit::GroupLabel) ? doc->canvas.find_item(h.id) : nullptr;
                if (it) {
                        if (it->kind == ItemKind::Text) begin_edit(doc, it->id);
                        else if (it->kind == ItemKind::Group) open_label_editor(doc, it->id, "");
                        else if (it->kind == ItemKind::Link) SDL_OpenURL(it->text.c_str());
                        else if (it->kind == ItemKind::File) {
                                std::string root = m_host.root_dir ? m_host.root_dir() : "";
                                std::string full = fs::exists(it->text) || root.empty() ? it->text : fs::join(root, it->text);
                                if (fs::extension(full) == ".canvas" && m_host.open_canvas) m_host.open_canvas(full);
                        }
                        return;
                }
                if (h.kind == Hit::Edge) {
                        open_label_editor(doc, "", h.id);
                        return;
                }
                if (h.kind == Hit::None) {
                        // Double click on the empty canvas: new card, ready to type
                        Item* card = create_item(doc, Tool::Note, snap(m_press_wx - 130), snap(m_press_wy - 30), 0, 0, true);
                        if (card) begin_edit(doc, card->id, true);
                        return;
                }
        }

        switch (h.kind) {
        case Hit::Handle: {
                Item* it = doc->canvas.find_item(h.id);
                if (!it) break;
                m_drag = h.handle >= 8 ? Drag::LineEnd : Drag::Resize;
                m_resize_id = h.id;
                m_handle = h.handle;
                m_drag_start.emplace_back(it->id, *it);
                return;
        }
        case Hit::Anchor:
                m_drag = Drag::Connect;
                m_connect_from = h.id;
                m_connect_side = h.side;
                m_connect_to.clear();
                m_connect_to_side = Side::None;
                return;
        case Hit::Item:
        case Hit::GroupLabel: {
                if (io.KeyShift || io.KeyCtrl) {
                        doc->toggle_selected(h.id);
                        if (!doc->is_selected(h.id)) { m_drag = Drag::None; return; }
                } else if (!doc->is_selected(h.id)) {
                        doc->select_only(h.id);
                }
                doc->selected_edge.clear();
                // Items that move: the selection and everything inside selected groups
                std::vector<std::string> ids = doc->selection;
                for (const auto& id : doc->selection) {
                        const Item* g = doc->canvas.find_item(id);
                        if (!g || g->kind != ItemKind::Group) continue;
                        Rect gr = g->bounds();
                        for (const auto& other : doc->canvas.items)
                                if (other.id != g->id && other.bounds().inside(gr) &&
                                    std::find(ids.begin(), ids.end(), other.id) == ids.end())
                                        ids.push_back(other.id);
                }
                for (const auto& id : ids)
                        if (const Item* it = doc->canvas.find_item(id)) m_drag_start.emplace_back(id, *it);
                m_drag = Drag::Pending;
                return;
        }
        case Hit::Edge:
                doc->selection.clear();
                doc->selected_edge = h.id;
                m_drag = Drag::None;
                return;
        case Hit::None:
                m_marquee_base.clear();
                if (io.KeyShift || io.KeyCtrl) m_marquee_base = doc->selection;
                else doc->clear_selection();
                m_drag = Drag::Marquee;
                return;
        }
}

void CanvasView::apply_resize(Document* doc, double wx, double wy, bool keep_ratio)
{
        if (m_drag_start.empty()) return;
        Item* it = doc->canvas.find_item(m_resize_id);
        if (!it) return;
        const Item& s = m_drag_start[0].second;
        Rect r = s.bounds();
        double dx = wx - m_press_wx, dy = wy - m_press_wy;
        int h = m_handle;
        bool left = h == 0 || h == 6 || h == 7, right = h == 2 || h == 3 || h == 4;
        bool top = h == 0 || h == 1 || h == 2, bottom = h == 4 || h == 5 || h == 6;
        double x0 = r.x, y0 = r.y, x1 = r.x + r.w, y1 = r.y + r.h;
        if (left) x0 = snap(x0 + dx);
        if (right) x1 = snap(x1 + dx);
        if (top) y0 = snap(y0 + dy);
        if (bottom) y1 = snap(y1 + dy);

        double min_w = it->is_node() ? 60 : 4, min_h = it->is_node() ? 40 : 4;
        if (left) x0 = std::min(x0, x1 - min_w); else x1 = std::max(x1, x0 + min_w);
        if (top) y0 = std::min(y0, y1 - min_h); else y1 = std::max(y1, y0 + min_h);

        bool corner = (left || right) && (top || bottom);
        if (keep_ratio && corner && r.w > 0 && r.h > 0) {
                double ratio = r.w / r.h;
                double w = x1 - x0, hh = y1 - y0;
                if (w / r.w > hh / r.h) hh = w / ratio; else w = hh * ratio;
                if (left) x0 = x1 - w; else x1 = x0 + w;
                if (top) y0 = y1 - hh; else y1 = y0 + hh;
        }
        it->x = x0;
        it->y = y0;
        it->w = x1 - x0;
        it->h = y1 - y0;
}

void CanvasView::update_drag(Document* doc)
{
        ImGuiIO& io = ImGui::GetIO();
        to_world(io.MousePos, m_cur_wx, m_cur_wy);
        float moved = std::hypot(io.MousePos.x - m_press_screen.x, io.MousePos.y - m_press_screen.y);

        switch (m_drag) {
        case Drag::Pan:
                doc->cam.pan_x -= io.MouseDelta.x / scale();
                doc->cam.pan_y -= io.MouseDelta.y / scale();
                break;
        case Drag::Pending:
                if (moved < 3.0f * m_ui_scale) break;
                m_drag = Drag::Move;
                [[fallthrough]];
        case Drag::Move: {
                if (m_drag_start.empty()) break;
                take_checkpoint(doc);
                double dx = m_cur_wx - m_press_wx, dy = m_cur_wy - m_press_wy;
                // Snap the item under the mouse to the grid, the others follow
                const Item* lead = nullptr;
                for (auto& p : m_drag_start)
                        if (p.first == m_press_hit.id) lead = &p.second;
                if (!lead) lead = &m_drag_start[0].second;
                if (lead->kind == ItemKind::Line) {
                        dx = snap(lead->x + dx) - lead->x;
                        dy = snap(lead->y + dy) - lead->y;
                } else {
                        Rect lr = lead->bounds();
                        dx = snap(lr.x + dx) - lr.x;
                        dy = snap(lr.y + dy) - lr.y;
                }
                for (auto& p : m_drag_start) {
                        Item* it = doc->canvas.find_item(p.first);
                        if (!it) continue;
                        Item moved_item = p.second;
                        moved_item.move_by(dx, dy);
                        it->x = moved_item.x; it->y = moved_item.y;
                        it->x2 = moved_item.x2; it->y2 = moved_item.y2;
                }
                break;
        }
        case Drag::Resize:
                if (moved < 1.0f) break;
                take_checkpoint(doc);
                apply_resize(doc, m_cur_wx, m_cur_wy, io.KeyShift);
                break;
        case Drag::LineEnd: {
                if (moved < 1.0f) break;
                take_checkpoint(doc);
                Item* it = doc->canvas.find_item(m_resize_id);
                if (!it) break;
                double fx = m_handle == 8 ? it->x2 : it->x, fy = m_handle == 8 ? it->y2 : it->y;
                double nx = snap(m_cur_wx), ny = snap(m_cur_wy);
                if (io.KeyShift) {
                        // 15 degree steps
                        double ang = std::atan2(m_cur_wy - fy, m_cur_wx - fx);
                        double len = std::hypot(m_cur_wx - fx, m_cur_wy - fy);
                        ang = std::round(ang / (SDL_PI_D / 12)) * (SDL_PI_D / 12);
                        nx = fx + std::cos(ang) * len;
                        ny = fy + std::sin(ang) * len;
                }
                if (m_handle == 8) { it->x = nx; it->y = ny; } else { it->x2 = nx; it->y2 = ny; }
                break;
        }
        case Drag::Create: {
                double cx = snap(m_cur_wx), cy = snap(m_cur_wy);
                if (io.KeyShift) {
                        if (m_create_tool == Tool::Line) {
                                double ang = std::atan2(m_cur_wy - m_press_wy, m_cur_wx - m_press_wx);
                                double len = std::hypot(m_cur_wx - m_press_wx, m_cur_wy - m_press_wy);
                                ang = std::round(ang / (SDL_PI_D / 12)) * (SDL_PI_D / 12);
                                cx = m_press_wx + std::cos(ang) * len;
                                cy = m_press_wy + std::sin(ang) * len;
                        } else {
                                // squares and circles
                                double w = cx - m_press_wx, h = cy - m_press_wy;
                                double side = std::max(std::fabs(w), std::fabs(h));
                                cx = m_press_wx + (w < 0 ? -side : side);
                                cy = m_press_wy + (h < 0 ? -side : side);
                        }
                }
                m_cur_wx = cx;
                m_cur_wy = cy;
                break;
        }
        case Drag::Connect: {
                m_connect_to.clear();
                m_connect_to_side = Side::None;
                Hit h = hit_test(m_cur_wx, m_cur_wy);
                const Item* t = (h.kind == Hit::Item || h.kind == Hit::Anchor || h.kind == Hit::GroupLabel)
                                        ? doc->canvas.find_item(h.id) : nullptr;
                if (t && t->can_connect() && t->id != m_connect_from) {
                        m_connect_to = t->id;
                        m_connect_to_side = h.kind == Hit::Anchor ? h.side : nearest_side(t->bounds(), m_cur_wx, m_cur_wy);
                }
                break;
        }
        case Drag::Marquee: {
                Rect m = { std::min(m_press_wx, m_cur_wx), std::min(m_press_wy, m_cur_wy), std::fabs(m_cur_wx - m_press_wx),
                           std::fabs(m_cur_wy - m_press_wy) };
                doc->selection = m_marquee_base;
                doc->selected_edge.clear();
                if (moved < 3.0f) break;
                for (const auto& it : doc->canvas.items) {
                        // Groups only when they are completely inside, so that
                        // selecting cards in a group does not select the group
                        bool hit = it.kind == ItemKind::Group ? it.bounds().inside(m) : it.bounds().intersects(m);
                        if (hit) doc->add_selected(it.id);
                }
                break;
        }
        default:
                break;
        }
}

void CanvasView::end_drag(Document* doc)
{
        ImGuiIO& io = ImGui::GetIO();
        float moved = std::hypot(io.MousePos.x - m_press_screen.x, io.MousePos.y - m_press_screen.y);
        switch (m_drag) {
        case Drag::Create: {
                bool clicked = moved < 4.0f * m_ui_scale;
                Item* it = create_item(doc, m_create_tool, m_press_wx, m_press_wy, m_cur_wx, m_cur_wy, clicked);
                if (it && it->kind == ItemKind::Text) begin_edit(doc, it->id, true);
                tool = Tool::Select;
                break;
        }
        case Drag::Connect: {
                const Item* from = doc->canvas.find_item(m_connect_from);
                if (!from) break;
                if (!m_connect_to.empty()) {
                        doc->checkpoint();
                        Edge e;
                        e.id = doc->canvas.new_id();
                        e.from = m_connect_from;
                        e.from_side = m_connect_side;
                        e.to = m_connect_to;
                        e.to_side = m_connect_to_side;
                        doc->canvas.edges.push_back(e);
                        doc->clear_selection();
                        doc->selected_edge = e.id;
                        doc->mark_changed();
                } else if (moved > 30.0f * m_ui_scale) {
                        // Dropped on the empty canvas: a new card, connected
                        doc->checkpoint();
                        Item card;
                        card.kind = ItemKind::Text;
                        card.id = doc->canvas.new_id();
                        card.w = 260;
                        card.h = 60;
                        Side to_side;
                        switch (m_connect_side) {
                        case Side::Left: card.x = m_cur_wx - card.w; card.y = m_cur_wy - card.h / 2; to_side = Side::Right; break;
                        case Side::Right: card.x = m_cur_wx; card.y = m_cur_wy - card.h / 2; to_side = Side::Left; break;
                        case Side::Top: card.x = m_cur_wx - card.w / 2; card.y = m_cur_wy - card.h; to_side = Side::Bottom; break;
                        default: card.x = m_cur_wx - card.w / 2; card.y = m_cur_wy; to_side = Side::Top; break;
                        }
                        card.x = snap(card.x);
                        card.y = snap(card.y);
                        std::string id = card.id;
                        doc->canvas.items.push_back(card);
                        Edge e;
                        e.id = doc->canvas.new_id();
                        e.from = m_connect_from;
                        e.from_side = m_connect_side;
                        e.to = id;
                        e.to_side = to_side;
                        doc->canvas.edges.push_back(e);
                        doc->mark_changed();
                        begin_edit(doc, id, true);
                }
                break;
        }
        case Drag::Pending:
                // A click (no drag) on one item of a multiple selection selects only it
                if (!io.KeyShift && !io.KeyCtrl && (m_press_hit.kind == Hit::Item || m_press_hit.kind == Hit::GroupLabel))
                        doc->select_only(m_press_hit.id);
                break;
        case Drag::Move:
        case Drag::Resize:
        case Drag::LineEnd:
                if (m_changed) doc->mark_changed();
                break;
        default:
                break;
        }
        m_drag = Drag::None;
        m_drag_start.clear();
        m_connect_to.clear();
}

void CanvasView::update_cursor()
{
        ImGuiMouseCursor cur = ImGuiMouseCursor_Arrow;
        Drag d = m_drag;
        const Hit& h = m_hover;
        int handle = d == Drag::Resize || d == Drag::LineEnd ? m_handle : (h.kind == Hit::Handle ? h.handle : -1);
        if (d == Drag::Pan || (d == Drag::None && (tool == Tool::Hand || m_space_pan))) cur = ImGuiMouseCursor_ResizeAll;
        else if (handle == 0 || handle == 4) cur = ImGuiMouseCursor_ResizeNWSE;
        else if (handle == 2 || handle == 6) cur = ImGuiMouseCursor_ResizeNESW;
        else if (handle == 1 || handle == 5) cur = ImGuiMouseCursor_ResizeNS;
        else if (handle == 3 || handle == 7) cur = ImGuiMouseCursor_ResizeEW;
        else if (handle >= 8) cur = ImGuiMouseCursor_Hand;
        else if (d == Drag::Connect || (d == Drag::None && (h.kind == Hit::Anchor || h.kind == Hit::Edge))) cur = ImGuiMouseCursor_Hand;
        else if (d == Drag::Create || (d == Drag::None && tool != Tool::Select && tool != Tool::Hand)) cur = ImGuiMouseCursor_Arrow;
        else if (d == Drag::Move) cur = ImGuiMouseCursor_ResizeAll;
        ImGui::SetMouseCursor(cur);
}

void CanvasView::handle_mouse(Document* doc)
{
        ImGuiIO& io = ImGui::GetIO();
        m_space_pan = m_keys_enabled && ImGui::IsKeyDown(ImGuiKey_Space) && !io.WantTextInput;

        if (m_drag == Drag::None) {
                double wx, wy;
                to_world(io.MousePos, wx, wy);
                m_hover = m_hovered ? hit_test(wx, wy) : Hit{};
        }

        // Wheel: pan (zoom with Ctrl), or the other way round if configured
        if (m_hovered && (io.MouseWheel != 0.0f || io.MouseWheelH != 0.0f)) {
                bool zoom = settings.wheel_zooms ? !io.KeyCtrl : io.KeyCtrl;
                if (zoom) {
                        double wx, wy;
                        to_world(io.MousePos, wx, wy);
                        m_anim = false;
                        zoom_at(doc->cam, std::pow(1.15, (double)io.MouseWheel), wx, wy);
                } else {
                        float wh = io.MouseWheelH, wv = io.MouseWheel;
                        if (io.KeyShift && wh == 0.0f) { wh = wv; wv = 0.0f; }
                        m_anim = false;
                        doc->cam.pan_x -= wh * 60.0 / scale();
                        doc->cam.pan_y -= wv * 60.0 / scale();
                }
        }

        if (m_drag == Drag::None && m_hovered) {
                for (int b = 0; b < 3; b++) {
                        if (ImGui::IsMouseClicked(b)) {
                                begin_drag(doc, b);
                                break;
                        }
                }
        }
        if (m_drag != Drag::None) {
                update_drag(doc);
                if (!ImGui::IsMouseDown(m_drag_button)) end_drag(doc);
        }
        if (m_hovered || m_drag != Drag::None) update_cursor();
}

/* ------------------------------------------------------------------------
 * Keyboard
 */
void CanvasView::handle_keys(Document* doc)
{
        ImGuiIO& io = ImGui::GetIO();
        if (!m_keys_enabled || io.WantTextInput || !m_edit_id.empty()) return;
        if (ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId)) return;
        bool ctrl = io.KeyCtrl, shift = io.KeyShift;

        if (ImGui::IsKeyPressed(ImGuiKey_Delete, false) || ImGui::IsKeyPressed(ImGuiKey_Backspace, false))
                delete_selection(doc);
        if (ImGui::IsKeyPressed(ImGuiKey_Escape, false)) {
                if (m_drag != Drag::None) m_drag = Drag::None;
                else if (tool != Tool::Select) tool = Tool::Select;
                else doc->clear_selection();
        }
        if (ImGui::IsKeyPressed(ImGuiKey_Enter, false) || ImGui::IsKeyPressed(ImGuiKey_F2, false)) {
                if (doc->selection.size() == 1) {
                        Item* it = doc->canvas.find_item(doc->selection[0]);
                        if (it && it->kind == ItemKind::Text) begin_edit(doc, it->id);
                        else if (it && it->kind == ItemKind::Group) open_label_editor(doc, it->id, "");
                } else if (!doc->selected_edge.empty()) {
                        open_label_editor(doc, "", doc->selected_edge);
                }
        }

        if (ctrl) {
                if (ImGui::IsKeyPressed(ImGuiKey_Z, false)) { if (shift) redo(doc); else undo(doc); }
                if (ImGui::IsKeyPressed(ImGuiKey_Y, false)) redo(doc);
                if (ImGui::IsKeyPressed(ImGuiKey_C, false)) copy_selection(doc, false);
                if (ImGui::IsKeyPressed(ImGuiKey_X, false)) copy_selection(doc, true);
                if (ImGui::IsKeyPressed(ImGuiKey_V, false)) paste(doc);
                if (ImGui::IsKeyPressed(ImGuiKey_D, false)) duplicate_selection(doc);
                if (ImGui::IsKeyPressed(ImGuiKey_A, false)) select_all(doc);
                if (ImGui::IsKeyPressed(ImGuiKey_Equal, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadAdd, false)) zoom_by(doc, 1.25);
                if (ImGui::IsKeyPressed(ImGuiKey_Minus, false) || ImGui::IsKeyPressed(ImGuiKey_KeypadSubtract, false)) zoom_by(doc, 0.8);
                if (ImGui::IsKeyPressed(ImGuiKey_0, false) || ImGui::IsKeyPressed(ImGuiKey_Keypad0, false)) reset_zoom(doc);
                if (ImGui::IsKeyPressed(ImGuiKey_RightBracket, false)) bring_to_front(doc, true);
                if (ImGui::IsKeyPressed(ImGuiKey_LeftBracket, false)) bring_to_front(doc, false);
                return;
        }

        if (shift && ImGui::IsKeyPressed(ImGuiKey_1, false)) zoom_to_fit(doc, false);
        if (shift && ImGui::IsKeyPressed(ImGuiKey_2, false) && !doc->selection.empty()) zoom_to_fit(doc, true);

        if (!shift && !io.KeyAlt && !io.KeySuper) {
                if (ImGui::IsKeyPressed(ImGuiKey_V, false)) tool = Tool::Select;
                if (ImGui::IsKeyPressed(ImGuiKey_H, false)) tool = Tool::Hand;
                if (ImGui::IsKeyPressed(ImGuiKey_N, false)) tool = Tool::Note;
                if (ImGui::IsKeyPressed(ImGuiKey_G, false)) tool = Tool::Group;
                if (ImGui::IsKeyPressed(ImGuiKey_R, false)) tool = Tool::Rect;
                if (ImGui::IsKeyPressed(ImGuiKey_O, false) || ImGui::IsKeyPressed(ImGuiKey_E, false)) tool = Tool::Ellipse;
                if (ImGui::IsKeyPressed(ImGuiKey_L, false)) tool = Tool::Line;
        }

        // Arrow keys move the selection
        double step = shift ? GRID * 5 : (settings.snap_to_grid ? GRID : 1.0);
        double dx = 0, dy = 0;
        if (ImGui::IsKeyPressed(ImGuiKey_LeftArrow)) dx = -step;
        if (ImGui::IsKeyPressed(ImGuiKey_RightArrow)) dx = step;
        if (ImGui::IsKeyPressed(ImGuiKey_UpArrow)) dy = -step;
        if (ImGui::IsKeyPressed(ImGuiKey_DownArrow)) dy = step;
        if ((dx != 0 || dy != 0) && !doc->selection.empty()) {
                doc->checkpoint();
                for (const auto& id : doc->selection)
                        if (Item* it = doc->canvas.find_item(id)) it->move_by(dx, dy);
                doc->mark_changed();
        }
}

/* ------------------------------------------------------------------------
 * Floating tool bars
 */
static bool begin_overlay(const char* name, ImVec2 pos, ImVec2 pivot, float scale)
{
        ImGui::SetNextWindowPos(pos, ImGuiCond_Always, pivot);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(5 * scale, 5 * scale));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2 * scale, 2 * scale));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, theme::im4(theme::rgb(0x26, 0x26, 0x26)));
        ImGui::PushStyleColor(ImGuiCol_Border, theme::im4(theme::rgb(0x3a, 0x3a, 0x3a)));
        bool open = ImGui::Begin(name, nullptr,
                                 ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                         ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                         ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoMove);
        return open;
}

static void end_overlay()
{
        ImGui::End();
        ImGui::PopStyleColor(2);
        ImGui::PopStyleVar(3);
}

static void toolbar_separator(float scale, bool vertical)
{
        ImVec2 p = ImGui::GetCursorScreenPos();
        ImDrawList* dl = ImGui::GetWindowDrawList();
        float s = 28 * scale;
        if (vertical) {
                dl->AddLine(ImVec2(p.x + 4 * scale, p.y + 2 * scale), ImVec2(p.x + s - 4 * scale, p.y + 2 * scale),
                            theme::im(theme::border_strong), 1.0f);
                ImGui::Dummy(ImVec2(s, 5 * scale));
        } else {
                dl->AddLine(ImVec2(p.x + 3 * scale, p.y + 5 * scale), ImVec2(p.x + 3 * scale, p.y + s - 5 * scale),
                            theme::im(theme::border_strong), 1.0f);
                ImGui::Dummy(ImVec2(6 * scale, s));
        }
}

void CanvasView::toolbar_ui(Document* doc)
{
        (void)doc;
        float s = m_ui_scale;
        if (!begin_overlay("##cv_tools", ImVec2(m_origin.x + m_size.x / 2, m_origin.y + m_size.y - 14 * s), ImVec2(0.5f, 1.0f), s)) {
                end_overlay();
                return;
        }
        struct ToolDef { Tool t; Icon icon; const char* tip; };
        static const ToolDef tools[] = {
                { Tool::Select, Icon::Select, "Select  (V)" },
                { Tool::Hand, Icon::Hand, "Pan  (H, or hold Space)" },
                { Tool::Note, Icon::Card, "Add card  (N)" },
                { Tool::Group, Icon::Group, "Add group  (G)" },
                { Tool::Rect, Icon::Rect, "Rectangle  (R)" },
                { Tool::Ellipse, Icon::Ellipse, "Ellipse / circle  (O, Shift = circle)" },
                { Tool::Line, Icon::Line, "Line  (L, Shift = 15\xC2\xB0 steps)" },
        };
        float bs = 28 * s;
        for (size_t i = 0; i < sizeof(tools) / sizeof(tools[0]); i++) {
                if (i) ImGui::SameLine();
                if (i == 2) { toolbar_separator(s, false); ImGui::SameLine(); }
                if (i == 4) { toolbar_separator(s, false); ImGui::SameLine(); }
                if (icon_button(tools[i].tip, tools[i].icon, bs, tool == tools[i].t, tools[i].tip)) tool = tools[i].t;
        }
        end_overlay();
}

void CanvasView::controls_ui(Document* doc)
{
        float s = m_ui_scale;
        float bs = 28 * s;
        if (!begin_overlay("##cv_controls", ImVec2(m_origin.x + m_size.x - 12 * s, m_origin.y + 12 * s), ImVec2(1.0f, 0.0f), s)) {
                end_overlay();
                return;
        }
        if (icon_button("zin", Icon::Plus, bs, false, "Zoom in  (Ctrl + =)")) zoom_by(doc, 1.25);
        if (icon_button("zreset", Icon::ResetZoom, bs, false, "Reset zoom to 100%  (Ctrl + 0)")) reset_zoom(doc);
        if (icon_button("zfit", Icon::Fit, bs, false, "Zoom to fit  (Shift + 1)")) zoom_to_fit(doc, false);
        if (icon_button("zout", Icon::Minus, bs, false, "Zoom out  (Ctrl + -)")) zoom_by(doc, 0.8);
        toolbar_separator(s, true);
        if (icon_button("undo", Icon::Undo, bs, false, "Undo  (Ctrl + Z)", doc->can_undo())) undo(doc);
        if (icon_button("redo", Icon::Redo, bs, false, "Redo  (Ctrl + Shift + Z)", doc->can_redo())) redo(doc);
        toolbar_separator(s, true);
        if (icon_button("snap", Icon::Grid, bs, settings.snap_to_grid, "Snap to grid (hold Alt to move freely)"))
                settings.snap_to_grid = !settings.snap_to_grid;
        if (icon_button("help", Icon::Help, bs, false, nullptr)) ImGui::OpenPopup("##cv_help");
        if (ImGui::IsItemHovered() && !ImGui::IsPopupOpen("##cv_help")) ImGui::SetTooltip("Help");

        // Zoom level
        char buf[16];
        SDL_snprintf(buf, sizeof(buf), "%d%%", (int)std::lround(doc->cam.zoom * 100));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::text_faint));
        ImVec2 ts = ImGui::CalcTextSize(buf);
        ImGui::SetCursorPosX(ImGui::GetCursorPosX() + (bs - ts.x) / 2);
        ImGui::TextUnformatted(buf);
        ImGui::PopStyleColor();

        if (ImGui::BeginPopup("##cv_help")) {
                ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(8 * s, 4 * s));
                static const char* help[][2] = {
                        { "Add a card", "Double-click the canvas" },
                        { "Edit a card", "Double-click it, or Enter" },
                        { "Connect cards", "Drag from a dot on the side of a card" },
                        { "Select several", "Drag on the empty canvas, Shift + click" },
                        { "Pan", "Scroll, Space + drag, middle mouse button" },
                        { "Zoom", "Ctrl + scroll, Ctrl + = / Ctrl + -" },
                        { "Zoom to fit / selection", "Shift + 1 / Shift + 2" },
                        { "Tools", "V select, H pan, N card, G group, R rect, O ellipse, L line" },
                        { "Keep proportions / angles", "Hold Shift while resizing or drawing" },
                        { "Move without snapping", "Hold Alt" },
                        { "Copy / cut / paste / duplicate", "Ctrl + C / X / V / D" },
                        { "Undo / redo", "Ctrl + Z / Ctrl + Shift + Z" },
                        { "Bring forward / send back", "Ctrl + ] / Ctrl + [" },
                        { "Save (also saved automatically)", "Ctrl + S" },
                        { "New canvas / close tab", "Ctrl + N / Ctrl + W" },
                        { "Switch tabs", "Ctrl + Tab" },
                };
                if (ImGui::BeginTable("##help", 2)) {
                        for (auto& row : help) {
                                ImGui::TableNextRow();
                                ImGui::TableNextColumn();
                                ImGui::TextUnformatted(row[0]);
                                ImGui::TableNextColumn();
                                ImGui::TextDisabled("%s", row[1]);
                        }
                        ImGui::EndTable();
                }
                ImGui::Separator();
                ImGui::Checkbox("Scroll wheel zooms (instead of panning)", &settings.wheel_zooms);
                ImGui::Checkbox("Show dot grid", &settings.show_grid);
                ImGui::PopStyleVar();
                ImGui::EndPopup();
        }
        end_overlay();
}

bool CanvasView::color_menu(Document* doc)
{
        float s = m_ui_scale;
        float sz = 22 * s;
        bool picked = false;
        std::string current;
        if (doc->selection.size() >= 1) {
                if (const Item* it = doc->canvas.find_item(doc->selection[0])) current = it->color;
        } else if (Edge* e = doc->canvas.find_edge(doc->selected_edge)) {
                current = e->color;
        }
        const char* names[7] = { "Default", "Red", "Orange", "Yellow", "Green", "Cyan", "Purple" };
        for (int i = 0; i <= 6; i++) {
                if (i) ImGui::SameLine();
                std::string code = i == 0 ? "" : std::string(1, (char)('0' + i));
                ImGui::PushID(i);
                ImVec2 p = ImGui::GetCursorScreenPos();
                if (ImGui::InvisibleButton("##sw", ImVec2(sz, sz))) {
                        set_color(doc, code);
                        picked = true;
                }
                ImDrawList* dl = ImGui::GetWindowDrawList();
                ImVec2 c(p.x + sz / 2, p.y + sz / 2);
                SDL_FColor col = resolve_color(code, theme::rgb(0x55, 0x55, 0x55));
                dl->AddCircleFilled(c, sz * 0.38f, theme::im(col));
                if (i == 0) dl->AddLine(ImVec2(c.x - sz * 0.25f, c.y + sz * 0.25f), ImVec2(c.x + sz * 0.25f, c.y - sz * 0.25f),
                                        theme::im(theme::text_muted), 1.5f * s);
                if (current == code || ImGui::IsItemHovered())
                        dl->AddCircle(c, sz * 0.48f, theme::im(current == code ? theme::text_normal : theme::text_muted), 0, 1.5f * s);
                if (ImGui::IsItemHovered()) ImGui::SetTooltip("%s", names[i]);
                ImGui::PopID();
        }
        // Custom colour
        SDL_FColor cur = resolve_color(current, theme::rgb(0x88, 0x88, 0x88));
        float rgb[3] = { cur.r, cur.g, cur.b };
        ImGui::SameLine();
        if (ImGui::ColorEdit3("##custom", rgb, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_PickerHueWheel)) {
                // One undo step for each use of the colour picker
                static Uint64 last_change = 0;
                std::string hex = color_to_hex(SDL_FColor{ rgb[0], rgb[1], rgb[2], 1 });
                if (SDL_GetTicks() - last_change > 1500) doc->checkpoint();
                last_change = SDL_GetTicks();
                for (const auto& id : doc->selection)
                        if (Item* it = doc->canvas.find_item(id)) it->color = hex;
                if (Edge* e = doc->canvas.find_edge(doc->selected_edge)) e->color = hex;
                doc->mark_changed();
        }
        if (ImGui::IsItemHovered()) ImGui::SetTooltip("Custom colour");
        return picked;
}

void CanvasView::selection_toolbar_ui(Document* doc)
{
        if (m_drag != Drag::None && m_drag != Drag::Pending) return;
        if (!m_edit_id.empty()) return;
        bool has_items = !doc->selection.empty();
        Edge* edge = doc->canvas.find_edge(doc->selected_edge);
        if (!has_items && !edge) return;

        float s = m_ui_scale;
        ImVec2 anchor;
        if (has_items) {
                Rect b = selection_bounds(doc);
                anchor = to_screen(b.x + b.w / 2, b.y);
                // Groups have their label above them
                for (const auto& id : doc->selection) {
                        const Item* it = doc->canvas.find_item(id);
                        if (it && it->kind == ItemKind::Group && !it->text.empty()) {
                                Rect lr = group_label_rect(*it);
                                anchor.y = std::min(anchor.y, to_screen(0, lr.y).y);
                        }
                }
        } else {
                std::vector<SDL_FPoint> pts;
                bool ok;
                SDL_FPoint a, b, c, d;
                edge_geometry(*edge, pts, ok, a, b, c, d);
                if (!ok) return;
                anchor = to_screen(pts[pts.size() / 2].x, pts[pts.size() / 2].y);
                anchor.y -= 10 * s;
        }
        anchor.y -= 12 * s;
        anchor.x = SDL_clamp(anchor.x, m_origin.x + 120 * s, m_origin.x + m_size.x - 120 * s);
        anchor.y = SDL_clamp(anchor.y, m_origin.y + 50 * s, m_origin.y + m_size.y - 60 * s);

        float bs = 28 * s;
        if (!begin_overlay("##cv_selbar", anchor, ImVec2(0.5f, 1.0f), s)) {
                end_overlay();
                return;
        }
        if (icon_button("del", Icon::Trash, bs, false, "Delete  (Del)")) delete_selection(doc);
        ImGui::SameLine();
        if (icon_button("col", Icon::Palette, bs, false, "Set colour")) ImGui::OpenPopup("##cv_colors");
        if (ImGui::BeginPopup("##cv_colors")) {
                if (color_menu(doc)) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
        }
        if (has_items) {
                ImGui::SameLine();
                if (icon_button("zoomsel", Icon::ZoomTo, bs, false, "Zoom to selection  (Shift + 2)")) zoom_to_fit(doc, true);
        }
        const Item* single = doc->selection.size() == 1 ? doc->canvas.find_item(doc->selection[0]) : nullptr;
        if ((single && (single->kind == ItemKind::Text || single->kind == ItemKind::Group)) || (!has_items && edge)) {
                ImGui::SameLine();
                const char* tip = single && single->kind == ItemKind::Text ? "Edit  (Enter)" : "Edit label  (Enter)";
                if (icon_button("edit", Icon::Pencil, bs, false, tip)) {
                        if (single && single->kind == ItemKind::Text) begin_edit(doc, single->id);
                        else if (single) open_label_editor(doc, single->id, "");
                        else open_label_editor(doc, "", edge->id);
                }
        }
        if (single && (single->kind == ItemKind::Rect || single->kind == ItemKind::Ellipse)) {
                ImGui::SameLine();
                if (icon_button("fill", Icon::Fill, bs, single->filled, "Fill")) {
                        doc->checkpoint();
                        doc->canvas.find_item(single->id)->filled = !single->filled;
                        doc->mark_changed();
                }
        }
        if ((single && single->kind == ItemKind::Line) || (!has_items && edge)) {
                ImGui::SameLine();
                bool on = single ? single->arrow_end : edge->arrow_to;
                if (icon_button("arrow", Icon::ArrowRight, bs, on, "Arrow at the end")) {
                        doc->checkpoint();
                        if (single) doc->canvas.find_item(single->id)->arrow_end = !on;
                        else edge->arrow_to = !on;
                        doc->mark_changed();
                }
        }
        end_overlay();
}

static void stroke_menu(Document* doc)
{
        static const double widths[] = { 1, 2, 4, 8 };
        for (double w : widths) {
                char label[32];
                SDL_snprintf(label, sizeof(label), "%g", w);
                bool cur = false;
                for (const auto& id : doc->selection)
                        if (const Item* it = doc->canvas.find_item(id)) cur = cur || it->stroke == w;
                if (ImGui::MenuItem(label, nullptr, cur)) {
                        doc->checkpoint();
                        for (const auto& id : doc->selection)
                                if (Item* it = doc->canvas.find_item(id)) if (it->is_shape()) it->stroke = w;
                        doc->mark_changed();
                }
        }
}

void CanvasView::context_menu_ui(Document* doc)
{
        if (!ImGui::BeginPopup("##cv_ctx")) {
                m_ctx_open = false;
                return;
        }
        bool items = !doc->selection.empty();
        Edge* edge = doc->canvas.find_edge(doc->selected_edge);
        const Item* single = doc->selection.size() == 1 ? doc->canvas.find_item(doc->selection[0]) : nullptr;

        if (items) {
                if (single && single->kind == ItemKind::Text && ImGui::MenuItem("Edit", "Enter")) begin_edit(doc, single->id);
                if (single && single->kind == ItemKind::Group && ImGui::MenuItem("Edit label", "Enter")) open_label_editor(doc, single->id, "");
                if (single && single->kind == ItemKind::Link && ImGui::MenuItem("Open link in browser")) SDL_OpenURL(single->text.c_str());
                if (single && single->kind == ItemKind::File && fs::extension(single->text) == ".canvas" && ImGui::MenuItem("Open canvas")) {
                        std::string root = m_host.root_dir ? m_host.root_dir() : "";
                        std::string full = fs::exists(single->text) || root.empty() ? single->text : fs::join(root, single->text);
                        if (m_host.open_canvas) m_host.open_canvas(full);
                }
                if (ImGui::BeginMenu("Colour")) {
                        color_menu(doc);
                        ImGui::EndMenu();
                }
                bool shapes = false, lines = false, fills = false;
                for (const auto& id : doc->selection)
                        if (const Item* it = doc->canvas.find_item(id)) {
                                shapes = shapes || it->is_shape();
                                lines = lines || it->kind == ItemKind::Line;
                                fills = fills || it->kind == ItemKind::Rect || it->kind == ItemKind::Ellipse;
                        }
                if (fills) {
                        bool filled = single ? single->filled : false;
                        if (ImGui::MenuItem("Fill", nullptr, filled)) {
                                doc->checkpoint();
                                for (const auto& id : doc->selection)
                                        if (Item* it = doc->canvas.find_item(id)) it->filled = !filled;
                                doc->mark_changed();
                        }
                }
                if (shapes && ImGui::BeginMenu("Stroke width")) {
                        stroke_menu(doc);
                        ImGui::EndMenu();
                }
                if (lines) {
                        bool start = single && single->arrow_start, end = single && single->arrow_end;
                        if (ImGui::MenuItem("Arrow at the start", nullptr, start)) {
                                doc->checkpoint();
                                for (const auto& id : doc->selection)
                                        if (Item* it = doc->canvas.find_item(id)) if (it->kind == ItemKind::Line) it->arrow_start = !start;
                                doc->mark_changed();
                        }
                        if (ImGui::MenuItem("Arrow at the end", nullptr, end)) {
                                doc->checkpoint();
                                for (const auto& id : doc->selection)
                                        if (Item* it = doc->canvas.find_item(id)) if (it->kind == ItemKind::Line) it->arrow_end = !end;
                                doc->mark_changed();
                        }
                }
                ImGui::Separator();
                if (ImGui::MenuItem("Bring to front", "Ctrl+]")) bring_to_front(doc, true);
                if (ImGui::MenuItem("Send to back", "Ctrl+[")) bring_to_front(doc, false);
                if (ImGui::MenuItem("Zoom to selection", "Shift+2")) zoom_to_fit(doc, true);
                ImGui::Separator();
                if (ImGui::MenuItem("Copy", "Ctrl+C")) copy_selection(doc, false);
                if (ImGui::MenuItem("Cut", "Ctrl+X")) copy_selection(doc, true);
                if (ImGui::MenuItem("Duplicate", "Ctrl+D")) duplicate_selection(doc);
                ImGui::Separator();
                ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::error));
                if (ImGui::MenuItem("Delete", "Del")) delete_selection(doc);
                ImGui::PopStyleColor();
        } else if (edge) {
                if (ImGui::MenuItem("Edit label", "Enter")) open_label_editor(doc, "", edge->id);
                if (ImGui::BeginMenu("Colour")) {
                        color_menu(doc);
                        ImGui::EndMenu();
                }
                if (ImGui::MenuItem("Arrow at the start", nullptr, edge->arrow_from)) {
                        doc->checkpoint();
                        edge->arrow_from = !edge->arrow_from;
                        doc->mark_changed();
                }
                if (ImGui::MenuItem("Arrow at the end", nullptr, edge->arrow_to)) {
                        doc->checkpoint();
                        edge->arrow_to = !edge->arrow_to;
                        doc->mark_changed();
                }
                if (ImGui::MenuItem("Reverse direction")) {
                        doc->checkpoint();
                        std::swap(edge->from, edge->to);
                        std::swap(edge->from_side, edge->to_side);
                        std::swap(edge->arrow_from, edge->arrow_to);
                        doc->mark_changed();
                }
                ImGui::Separator();
                ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::error));
                if (ImGui::MenuItem("Delete", "Del")) delete_selection(doc);
                ImGui::PopStyleColor();
        } else {
                double x = m_ctx_wx, y = m_ctx_wy;
                auto add = [&](Tool t) {
                        Item* it = create_item(doc, t, snap(x), snap(y), 0, 0, true);
                        if (it && it->kind == ItemKind::Text) begin_edit(doc, it->id, true);
                };
                if (ImGui::MenuItem("Add card")) add(Tool::Note);
                if (ImGui::MenuItem("Add group")) add(Tool::Group);
                if (ImGui::MenuItem("Add rectangle")) add(Tool::Rect);
                if (ImGui::MenuItem("Add ellipse")) add(Tool::Ellipse);
                if (ImGui::MenuItem("Add line")) add(Tool::Line);
                ImGui::Separator();
                if (ImGui::MenuItem("Paste", "Ctrl+V")) paste(doc);
                if (ImGui::MenuItem("Select all", "Ctrl+A")) select_all(doc);
                ImGui::Separator();
                if (ImGui::MenuItem("Zoom to fit", "Shift+1")) zoom_to_fit(doc, false);
                if (ImGui::MenuItem("Reset zoom", "Ctrl+0")) reset_zoom(doc);
        }
        ImGui::EndPopup();
}

/* ------------------------------------------------------------------------
 * Frame
 */
void CanvasView::ui(Document* doc, ImVec2 origin, ImVec2 size, float ui_scale, float px_per_pt, bool keys_enabled)
{
        if (doc != m_doc) {
                // Another tab became active
                stop_interaction();
                m_doc = doc;
        }
        m_origin = origin;
        m_size = ImVec2(std::max(size.x, 1.0f), std::max(size.y, 1.0f));
        m_ui_scale = ui_scale;
        m_ppp = px_per_pt;
        m_keys_enabled = keys_enabled;
        if (!doc) return;

        if (doc->needs_fit) {
                zoom_to_fit(doc, false, false);
                doc->needs_fit = false;
        }
        if (m_anim) {
                double t = (double)(SDL_GetTicks() - m_anim_start) / 220.0;
                if (t >= 1.0) {
                        doc->cam = m_anim_to;
                        m_anim = false;
                } else {
                        double e = 1 - (1 - t) * (1 - t) * (1 - t);   // ease out
                        double cx0, cy0, cx1, cy1;
                        cam_center(m_anim_from, m_size, m_ui_scale, cx0, cy0);
                        cam_center(m_anim_to, m_size, m_ui_scale, cx1, cy1);
                        double z = std::exp(std::log(m_anim_from.zoom) + (std::log(m_anim_to.zoom) - std::log(m_anim_from.zoom)) * e);
                        doc->cam = cam_from_center(cx0 + (cx1 - cx0) * e, cy0 + (cy1 - cy0) * e, z, m_size, m_ui_scale);
                }
        }

        // The canvas window: transparent, behind all other windows
        ImGui::SetNextWindowPos(origin);
        ImGui::SetNextWindowSize(m_size);
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::Begin("##canvas", nullptr,
                     ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                             ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus |
                             ImGuiWindowFlags_NoScrollWithMouse | ImGuiWindowFlags_NoNav);
        ImGui::PopStyleVar(2);
        ImGui::SetCursorScreenPos(origin);
        ImGui::InvisibleButton("##canvas_area", m_size,
                               ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight |
                                       ImGuiButtonFlags_MouseButtonMiddle);
        m_hovered = ImGui::IsItemHovered(ImGuiHoveredFlags_AllowWhenBlockedByActiveItem) &&
                    !ImGui::IsPopupOpen(nullptr, ImGuiPopupFlags_AnyPopupId | ImGuiPopupFlags_AnyPopupLevel);

        // Files dragged from the sidebar become file cards
        if (ImGui::BeginDragDropTarget()) {
                if (const ImGuiPayload* p = ImGui::AcceptDragDropPayload("OB_FILE")) {
                        std::string path((const char*)p->Data, (size_t)p->DataSize);
                        drop_file(doc, path, ImGui::GetIO().MousePos);
                }
                ImGui::EndDragDropTarget();
        }

        handle_mouse(doc);
        handle_keys(doc);
        context_menu_ui(doc);
        label_ui(doc);
        ImGui::End();

        editor_ui(doc);
        toolbar_ui(doc);
        controls_ui(doc);
        selection_toolbar_ui(doc);
}
