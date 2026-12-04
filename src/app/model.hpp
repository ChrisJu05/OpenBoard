/*
 * model.hpp - The data model of an OpenBoard canvas.
 *
 * A canvas holds items (cards, groups and shapes) and edges (connections
 * between cards). It is stored as a JSON Canvas file (".canvas"), the plain
 * text format of Obsidian Canvas:
 *
 *   nodes   text cards, file cards, link cards and groups (JSON Canvas)
 *   edges   connections between nodes (JSON Canvas)
 *   shapes  OpenBoard extension: rectangles, ellipses/circles and lines
 *
 * Obsidian ignores the "shapes" array, so canvases stay readable there. Keys
 * that OpenBoard does not know are kept in Item::extra / Edge::extra /
 * Canvas::extra and written back unchanged.
 */

#ifndef OPENBOARD_MODEL_HEADER_GUARD
#define OPENBOARD_MODEL_HEADER_GUARD

#include <SDL3/SDL.h>

#include <string>
#include <vector>

#include "json.hpp"

enum class ItemKind { Text, File, Link, Group, Rect, Ellipse, Line };

enum class Side { None, Top, Right, Bottom, Left };

struct Rect {
        double x = 0, y = 0, w = 0, h = 0;
        bool contains(double px, double py) const { return px >= x && py >= y && px <= x + w && py <= y + h; }
        bool intersects(const Rect& o) const { return x <= o.x + o.w && o.x <= x + w && y <= o.y + o.h && o.y <= y + h; }
        bool inside(const Rect& o) const { return x >= o.x && y >= o.y && x + w <= o.x + o.w && y + h <= o.y + o.h; }
};

struct Item {
        std::string id;
        ItemKind kind = ItemKind::Text;

        // Bounding box. Lines go from (x, y) to (x2, y2) instead.
        double x = 0, y = 0, w = 250, h = 60;
        double x2 = 0, y2 = 0;

        std::string text;     // text: markdown, file: path, link: url, group: label
        std::string subpath;  // file cards: optional "#heading"
        std::string color;    // "" = default, "1".."6" = preset, "#rrggbb" = custom

        // Shapes
        bool filled = false;          // rect / ellipse: fill the inside
        double stroke = 2.0;          // stroke width in canvas units
        bool arrow_start = false;     // lines
        bool arrow_end = false;       // lines

        json::Value extra;            // unknown keys, kept as they are

        bool is_node() const { return kind == ItemKind::Text || kind == ItemKind::File || kind == ItemKind::Link || kind == ItemKind::Group; }
        bool is_shape() const { return !is_node(); }
        bool is_card() const { return kind == ItemKind::Text || kind == ItemKind::File || kind == ItemKind::Link; }
        bool can_connect() const { return is_node(); }

        Rect bounds() const;               // bounding box (lines: of both end points)
        void move_by(double dx, double dy);
};

struct Edge {
        std::string id;
        std::string from, to;
        Side from_side = Side::None, to_side = Side::None;
        bool arrow_from = false;      // fromEnd == "arrow"
        bool arrow_to = true;         // toEnd == "arrow" (JSON Canvas default)
        std::string color;
        std::string label;
        json::Value extra;
};

struct Canvas {
        std::vector<Item> items;      // draw order, back to front
        std::vector<Edge> edges;
        json::Value extra;            // unknown top level keys
        // Nodes of types OpenBoard does not know (and the edges to them) are
        // kept as they are and written back unchanged
        std::vector<json::Value> other_nodes;
        std::vector<json::Value> other_edges;

        Item* find_item(const std::string& id);
        const Item* find_item(const std::string& id) const;
        Edge* find_edge(const std::string& id);
        int index_of(const std::string& id) const;
        void remove_item(const std::string& id);   // also removes its edges
        void remove_edge(const std::string& id);
        bool has_id(const std::string& id) const;
        std::string new_id() const;
};

// Serialisation
bool canvas_from_json(const std::string& text, Canvas& out, std::string* ptr_error = nullptr);
std::string canvas_to_json(const Canvas& c);

// Copies a part of a canvas (the given items and the edges between them)
std::string canvas_fragment_to_json(const Canvas& c, const std::vector<std::string>& ids);

// Helpers
const char* side_name(Side s);
Side side_from_name(const std::string& s);
std::string random_id();

// Colours: "" -> fallback, "1".."6" -> Obsidian presets, "#rrggbb" -> custom
SDL_FColor resolve_color(const std::string& c, SDL_FColor fallback);
std::string color_to_hex(SDL_FColor c);

// Geometry helpers for edges
void side_anchor(const Rect& r, Side s, double& ax, double& ay);
Side side_towards(const Rect& from, const Rect& to);
Side nearest_side(const Rect& r, double px, double py);

#endif
