/*
 * model.cpp - The data model of an OpenBoard canvas, JSON Canvas reading and
 * writing.
 */

#include "model.hpp"

#include <algorithm>
#include <cmath>

/* ------------------------------------------------------------------------
 * Item
 */
Rect Item::bounds() const
{
        if (kind == ItemKind::Line) {
                Rect r;
                r.x = std::min(x, x2);
                r.y = std::min(y, y2);
                r.w = std::fabs(x2 - x);
                r.h = std::fabs(y2 - y);
                return r;
        }
        return Rect{ x, y, w, h };
}

void Item::move_by(double dx, double dy)
{
        x += dx;
        y += dy;
        if (kind == ItemKind::Line) {
                x2 += dx;
                y2 += dy;
        }
}

/* ------------------------------------------------------------------------
 * Canvas
 */
Item* Canvas::find_item(const std::string& id)
{
        for (auto& it : items)
                if (it.id == id) return &it;
        return nullptr;
}

const Item* Canvas::find_item(const std::string& id) const
{
        for (const auto& it : items)
                if (it.id == id) return &it;
        return nullptr;
}

Edge* Canvas::find_edge(const std::string& id)
{
        for (auto& e : edges)
                if (e.id == id) return &e;
        return nullptr;
}

int Canvas::index_of(const std::string& id) const
{
        for (size_t i = 0; i < items.size(); i++)
                if (items[i].id == id) return (int)i;
        return -1;
}

void Canvas::remove_item(const std::string& id)
{
        items.erase(std::remove_if(items.begin(), items.end(),
                                   [&](const Item& it) { return it.id == id; }), items.end());
        edges.erase(std::remove_if(edges.begin(), edges.end(),
                                   [&](const Edge& e) { return e.from == id || e.to == id; }), edges.end());
        other_edges.erase(std::remove_if(other_edges.begin(), other_edges.end(),
                                         [&](const json::Value& e) {
                                                 return e.get_string("fromNode") == id || e.get_string("toNode") == id;
                                         }), other_edges.end());
}

void Canvas::remove_edge(const std::string& id)
{
        edges.erase(std::remove_if(edges.begin(), edges.end(),
                                   [&](const Edge& e) { return e.id == id; }), edges.end());
}

bool Canvas::has_id(const std::string& id) const
{
        if (find_item(id)) return true;
        for (const auto& e : edges)
                if (e.id == id) return true;
        return false;
}

std::string random_id()
{
        // 16 hex digits, like the ids Obsidian creates
        static const char* hex = "0123456789abcdef";
        std::string s;
        for (int i = 0; i < 16; i++) s += hex[SDL_rand(16)];
        return s;
}

std::string Canvas::new_id() const
{
        std::string id;
        do { id = random_id(); } while (has_id(id));
        return id;
}

/* ------------------------------------------------------------------------
 * Helpers
 */
const char* side_name(Side s)
{
        switch (s) {
        case Side::Top: return "top";
        case Side::Right: return "right";
        case Side::Bottom: return "bottom";
        case Side::Left: return "left";
        default: return "";
        }
}

Side side_from_name(const std::string& s)
{
        if (s == "top") return Side::Top;
        if (s == "right") return Side::Right;
        if (s == "bottom") return Side::Bottom;
        if (s == "left") return Side::Left;
        return Side::None;
}

static int hex_digit(char c)
{
        if (c >= '0' && c <= '9') return c - '0';
        if (c >= 'a' && c <= 'f') return c - 'a' + 10;
        if (c >= 'A' && c <= 'F') return c - 'A' + 10;
        return -1;
}

SDL_FColor resolve_color(const std::string& c, SDL_FColor fallback)
{
        // Obsidian (dark theme) canvas colour presets 1..6
        static const SDL_FColor presets[6] = {
                { 0xfb / 255.0f, 0x46 / 255.0f, 0x4c / 255.0f, 1.0f },   // 1 red
                { 0xe9 / 255.0f, 0x97 / 255.0f, 0x3f / 255.0f, 1.0f },   // 2 orange
                { 0xe0 / 255.0f, 0xde / 255.0f, 0x71 / 255.0f, 1.0f },   // 3 yellow
                { 0x44 / 255.0f, 0xcf / 255.0f, 0x6e / 255.0f, 1.0f },   // 4 green
                { 0x53 / 255.0f, 0xdf / 255.0f, 0xdd / 255.0f, 1.0f },   // 5 cyan
                { 0xa8 / 255.0f, 0x82 / 255.0f, 0xff / 255.0f, 1.0f },   // 6 purple
        };
        if (c.size() == 1 && c[0] >= '1' && c[0] <= '6') return presets[c[0] - '1'];
        if ((c.size() == 7 || c.size() == 4) && c[0] == '#') {
                int v[6];
                for (size_t i = 1; i < c.size(); i++) {
                        v[i - 1] = hex_digit(c[i]);
                        if (v[i - 1] < 0) return fallback;
                }
                if (c.size() == 4)
                        return SDL_FColor{ v[0] * 17 / 255.0f, v[1] * 17 / 255.0f, v[2] * 17 / 255.0f, 1.0f };
                return SDL_FColor{ (v[0] * 16 + v[1]) / 255.0f, (v[2] * 16 + v[3]) / 255.0f, (v[4] * 16 + v[5]) / 255.0f, 1.0f };
        }
        return fallback;
}

std::string color_to_hex(SDL_FColor c)
{
        char buf[8];
        auto b = [](float f) { return (int)std::lround(SDL_clamp(f, 0.0f, 1.0f) * 255.0f); };
        SDL_snprintf(buf, sizeof(buf), "#%02x%02x%02x", b(c.r), b(c.g), b(c.b));
        return buf;
}

void side_anchor(const Rect& r, Side s, double& ax, double& ay)
{
        switch (s) {
        case Side::Top: ax = r.x + r.w / 2; ay = r.y; break;
        case Side::Bottom: ax = r.x + r.w / 2; ay = r.y + r.h; break;
        case Side::Left: ax = r.x; ay = r.y + r.h / 2; break;
        case Side::Right: ax = r.x + r.w; ay = r.y + r.h / 2; break;
        default: ax = r.x + r.w / 2; ay = r.y + r.h / 2; break;
        }
}

Side side_towards(const Rect& from, const Rect& to)
{
        double dx = (to.x + to.w / 2) - (from.x + from.w / 2);
        double dy = (to.y + to.h / 2) - (from.y + from.h / 2);
        // Normalise by the size, so wide cards prefer left/right less eagerly
        double nx = dx / std::max(1.0, from.w + to.w);
        double ny = dy / std::max(1.0, from.h + to.h);
        if (std::fabs(nx) > std::fabs(ny)) return dx > 0 ? Side::Right : Side::Left;
        return dy > 0 ? Side::Bottom : Side::Top;
}

Side nearest_side(const Rect& r, double px, double py)
{
        double d[4] = {
                std::fabs(py - r.y),               // top
                std::fabs(px - (r.x + r.w)),       // right
                std::fabs(py - (r.y + r.h)),       // bottom
                std::fabs(px - r.x),               // left
        };
        int best = 0;
        for (int i = 1; i < 4; i++)
                if (d[i] < d[best]) best = i;
        static const Side sides[4] = { Side::Top, Side::Right, Side::Bottom, Side::Left };
        return sides[best];
}

/* ------------------------------------------------------------------------
 * Reading
 */
static const char* node_known_keys[] = { "id", "type", "x", "y", "width", "height", "text", "file",
                                         "subpath", "url", "label", "color", nullptr };
static const char* shape_known_keys[] = { "id", "type", "x", "y", "width", "height", "x1", "y1", "x2", "y2",
                                          "color", "fill", "strokeWidth", "startArrow", "endArrow", "z", nullptr };
static const char* edge_known_keys[] = { "id", "fromNode", "fromSide", "fromEnd", "toNode", "toSide", "toEnd",
                                         "color", "label", nullptr };

static json::Value collect_extra(const json::Value& v, const char** known)
{
        json::Value extra = json::Value::make_object();
        for (const auto& kv : v.obj) {
                bool is_known = false;
                for (const char** k = known; *k; k++)
                        if (kv.first == *k) { is_known = true; break; }
                if (!is_known) extra.obj.push_back(kv);
        }
        return extra;
}

static bool read_node(const json::Value& v, Item& it)
{
        if (!v.is_object()) return false;
        std::string type = v.get_string("type", "text");
        it.id = v.get_string("id");
        it.x = v.get_number("x");
        it.y = v.get_number("y");
        it.w = std::max(1.0, v.get_number("width", 250));
        it.h = std::max(1.0, v.get_number("height", 60));
        it.color = v.get_string("color");
        if (type == "text") {
                it.kind = ItemKind::Text;
                it.text = v.get_string("text");
        } else if (type == "file") {
                it.kind = ItemKind::File;
                it.text = v.get_string("file");
                it.subpath = v.get_string("subpath");
        } else if (type == "link") {
                it.kind = ItemKind::Link;
                it.text = v.get_string("url");
        } else if (type == "group") {
                it.kind = ItemKind::Group;
                it.text = v.get_string("label");
        } else {
                return false;   // unknown node types are not supported
        }
        it.extra = collect_extra(v, node_known_keys);
        // Keep "background" etc. of groups in extra (already done above)
        return true;
}

static bool read_shape(const json::Value& v, Item& it, double& z)
{
        if (!v.is_object()) return false;
        std::string type = v.get_string("type");
        it.id = v.get_string("id");
        it.color = v.get_string("color");
        it.stroke = std::max(0.5, v.get_number("strokeWidth", 2.0));
        it.filled = v.get_bool("fill", false);
        z = v.get_number("z", 1e18);
        if (type == "rect" || type == "ellipse") {
                it.kind = type == "rect" ? ItemKind::Rect : ItemKind::Ellipse;
                it.x = v.get_number("x");
                it.y = v.get_number("y");
                it.w = std::max(1.0, v.get_number("width", 100));
                it.h = std::max(1.0, v.get_number("height", 100));
        } else if (type == "line") {
                it.kind = ItemKind::Line;
                it.x = v.get_number("x1");
                it.y = v.get_number("y1");
                it.x2 = v.get_number("x2");
                it.y2 = v.get_number("y2");
                it.arrow_start = v.get_bool("startArrow", false);
                it.arrow_end = v.get_bool("endArrow", false);
        } else {
                return false;
        }
        it.extra = collect_extra(v, shape_known_keys);
        return true;
}

static bool read_edge(const json::Value& v, Edge& e)
{
        if (!v.is_object()) return false;
        e.id = v.get_string("id");
        e.from = v.get_string("fromNode");
        e.to = v.get_string("toNode");
        e.from_side = side_from_name(v.get_string("fromSide"));
        e.to_side = side_from_name(v.get_string("toSide"));
        e.arrow_from = v.get_string("fromEnd", "none") == "arrow";
        e.arrow_to = v.get_string("toEnd", "arrow") == "arrow";
        e.color = v.get_string("color");
        e.label = v.get_string("label");
        e.extra = collect_extra(v, edge_known_keys);
        return !e.from.empty() && !e.to.empty();
}

bool canvas_from_json(const std::string& text, Canvas& out, std::string* ptr_error)
{
        Canvas c;
        c.extra = json::Value::make_object();

        // An empty file is a valid, empty canvas (Obsidian creates those too)
        bool blank = true;
        for (char ch : text)
                if (ch != ' ' && ch != '\n' && ch != '\r' && ch != '\t') { blank = false; break; }
        if (blank) { out = std::move(c); return true; }

        json::Value root;
        if (!json::parse(text, root, ptr_error)) return false;
        if (!root.is_object()) {
                if (ptr_error) *ptr_error = "the file is not a JSON object";
                return false;
        }

        if (const json::Value* nodes = root.find("nodes")) {
                if (nodes->is_array())
                        for (const auto& v : nodes->arr) {
                                Item it;
                                if (read_node(v, it)) c.items.push_back(std::move(it));
                                else if (v.is_object()) c.other_nodes.push_back(v);
                        }
        }

        // Shapes are merged into the draw order at their "z" index
        std::vector<std::pair<double, Item>> shapes;
        if (const json::Value* arr = root.find("shapes")) {
                if (arr->is_array())
                        for (const auto& v : arr->arr) {
                                Item it;
                                double z;
                                if (read_shape(v, it, z)) shapes.emplace_back(z, std::move(it));
                        }
        }
        std::stable_sort(shapes.begin(), shapes.end(),
                         [](const auto& a, const auto& b) { return a.first < b.first; });
        for (auto& s : shapes) {
                size_t pos = s.first < 0 ? 0 : (size_t)std::min<double>(s.first, (double)c.items.size());
                c.items.insert(c.items.begin() + (long)pos, std::move(s.second));
        }

        // Every item needs a unique id
        for (size_t i = 0; i < c.items.size(); i++) {
                bool dup = c.items[i].id.empty();
                for (size_t k = 0; k < i && !dup; k++) dup = c.items[k].id == c.items[i].id;
                if (dup) c.items[i].id = c.new_id();
        }

        if (const json::Value* edges = root.find("edges")) {
                if (edges->is_array())
                        for (const auto& v : edges->arr) {
                                Edge e;
                                if (!read_edge(v, e)) continue;
                                if (!c.find_item(e.from) || !c.find_item(e.to)) {
                                        auto other = [&](const std::string& id) {
                                                for (const auto& n : c.other_nodes)
                                                        if (n.get_string("id") == id) return true;
                                                return c.find_item(id) != nullptr;
                                        };
                                        if (other(e.from) && other(e.to)) c.other_edges.push_back(v);
                                        continue;
                                }
                                if (e.id.empty() || c.has_id(e.id)) e.id = c.new_id();
                                c.edges.push_back(std::move(e));
                        }
        }

        for (const auto& kv : root.obj)
                if (kv.first != "nodes" && kv.first != "edges" && kv.first != "shapes")
                        c.extra.obj.push_back(kv);

        out = std::move(c);
        return true;
}

/* ------------------------------------------------------------------------
 * Writing
 */
static void put_extra(json::Value& o, const json::Value& extra)
{
        if (!extra.is_object()) return;
        for (const auto& kv : extra.obj)
                if (!o.find(kv.first)) o.obj.push_back(kv);
}

static json::Value node_to_json(const Item& it)
{
        using json::Value;
        Value o = Value::make_object();
        o.set("id", Value::make_string(it.id));
        switch (it.kind) {
        case ItemKind::Text: o.set("type", Value::make_string("text")); o.set("text", Value::make_string(it.text)); break;
        case ItemKind::File:
                o.set("type", Value::make_string("file"));
                o.set("file", Value::make_string(it.text));
                if (!it.subpath.empty()) o.set("subpath", Value::make_string(it.subpath));
                break;
        case ItemKind::Link: o.set("type", Value::make_string("link")); o.set("url", Value::make_string(it.text)); break;
        case ItemKind::Group:
                o.set("type", Value::make_string("group"));
                if (!it.text.empty()) o.set("label", Value::make_string(it.text));
                break;
        default: break;
        }
        o.set("x", Value::make_number(std::round(it.x)));
        o.set("y", Value::make_number(std::round(it.y)));
        o.set("width", Value::make_number(std::round(it.w)));
        o.set("height", Value::make_number(std::round(it.h)));
        if (!it.color.empty()) o.set("color", Value::make_string(it.color));
        put_extra(o, it.extra);
        return o;
}

static json::Value shape_to_json(const Item& it, size_t z)
{
        using json::Value;
        Value o = Value::make_object();
        o.set("id", Value::make_string(it.id));
        if (it.kind == ItemKind::Line) {
                o.set("type", Value::make_string("line"));
                o.set("x1", Value::make_number(std::round(it.x)));
                o.set("y1", Value::make_number(std::round(it.y)));
                o.set("x2", Value::make_number(std::round(it.x2)));
                o.set("y2", Value::make_number(std::round(it.y2)));
                if (it.arrow_start) o.set("startArrow", Value::make_bool(true));
                if (it.arrow_end) o.set("endArrow", Value::make_bool(true));
        } else {
                o.set("type", Value::make_string(it.kind == ItemKind::Rect ? "rect" : "ellipse"));
                o.set("x", Value::make_number(std::round(it.x)));
                o.set("y", Value::make_number(std::round(it.y)));
                o.set("width", Value::make_number(std::round(it.w)));
                o.set("height", Value::make_number(std::round(it.h)));
                if (it.filled) o.set("fill", Value::make_bool(true));
        }
        if (!it.color.empty()) o.set("color", Value::make_string(it.color));
        o.set("strokeWidth", Value::make_number(it.stroke));
        o.set("z", Value::make_number((double)z));
        put_extra(o, it.extra);
        return o;
}

static json::Value edge_to_json(const Edge& e)
{
        using json::Value;
        Value o = Value::make_object();
        o.set("id", Value::make_string(e.id));
        o.set("fromNode", Value::make_string(e.from));
        if (e.from_side != Side::None) o.set("fromSide", Value::make_string(side_name(e.from_side)));
        if (e.arrow_from) o.set("fromEnd", Value::make_string("arrow"));
        o.set("toNode", Value::make_string(e.to));
        if (e.to_side != Side::None) o.set("toSide", Value::make_string(side_name(e.to_side)));
        if (!e.arrow_to) o.set("toEnd", Value::make_string("none"));
        if (!e.color.empty()) o.set("color", Value::make_string(e.color));
        if (!e.label.empty()) o.set("label", Value::make_string(e.label));
        put_extra(o, e.extra);
        return o;
}

// Writes one array with one element per line, the way Obsidian formats canvases
static void write_array(std::string& out, const char* key, const std::vector<json::Value>& values, bool comma)
{
        out += "\t";
        json::write_string(out, key);
        out += ":[";
        for (size_t i = 0; i < values.size(); i++) {
                out += "\n\t\t";
                out += json::write_compact(values[i]);
                if (i + 1 < values.size()) out += ",";
        }
        if (!values.empty()) out += "\n\t";
        out += "]";
        if (comma) out += ",";
        out += "\n";
}

static std::string write_canvas(const Canvas& c, const std::vector<const Item*>& items,
                                const std::vector<const Edge*>& edges, bool with_extra)
{
        std::vector<json::Value> nodes, shapes, edge_values;
        for (size_t z = 0; z < items.size(); z++) {
                if (items[z]->is_node()) nodes.push_back(node_to_json(*items[z]));
                else shapes.push_back(shape_to_json(*items[z], z));
        }
        for (const Edge* e : edges) edge_values.push_back(edge_to_json(*e));
        if (with_extra) {
                nodes.insert(nodes.end(), c.other_nodes.begin(), c.other_nodes.end());
                edge_values.insert(edge_values.end(), c.other_edges.begin(), c.other_edges.end());
        }

        std::vector<std::pair<std::string, json::Value>> extra;
        if (with_extra && c.extra.is_object()) extra = c.extra.obj;

        std::string out = "{\n";
        bool has_shapes = !shapes.empty();
        write_array(out, "nodes", nodes, true);
        write_array(out, "edges", edge_values, has_shapes || !extra.empty());
        if (has_shapes) write_array(out, "shapes", shapes, !extra.empty());
        for (size_t i = 0; i < extra.size(); i++) {
                out += "\t";
                json::write_string(out, extra[i].first);
                out += ":";
                out += json::write_compact(extra[i].second);
                if (i + 1 < extra.size()) out += ",";
                out += "\n";
        }
        out += "}";
        return out;
}

std::string canvas_to_json(const Canvas& c)
{
        std::vector<const Item*> items;
        std::vector<const Edge*> edges;
        for (const auto& it : c.items) items.push_back(&it);
        for (const auto& e : c.edges) edges.push_back(&e);
        return write_canvas(c, items, edges, true);
}

std::string canvas_fragment_to_json(const Canvas& c, const std::vector<std::string>& ids)
{
        std::vector<const Item*> items;
        std::vector<const Edge*> edges;
        auto wanted = [&](const std::string& id) { return std::find(ids.begin(), ids.end(), id) != ids.end(); };
        for (const auto& it : c.items)
                if (wanted(it.id)) items.push_back(&it);
        for (const auto& e : c.edges)
                if (wanted(e.from) && wanted(e.to)) edges.push_back(&e);
        return write_canvas(c, items, edges, false);
}
