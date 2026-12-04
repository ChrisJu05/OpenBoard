/*
 * canvas_view.hpp - Shows and edits the canvas of the active document.
 *
 * The canvas is drawn with the Vertex Draw System (shapes, cards, edges) and
 * SDL3_ttf (text) into the window texture of the framework, which is twice
 * the window size and is scaled down when it is shown: that is the 2x
 * supersampling anti aliasing of the FrameworkSDL template. Mouse and
 * keyboard input comes from Dear ImGui (one invisible button that covers the
 * canvas area), so floating tool bars, menus and the text editor overlay
 * automatically get the input first.
 *
 * Coordinates: "world" = canvas units (the x/y/width/height of the file),
 * "screen" = window points (Dear ImGui and SDL events), "texture" = pixels
 * of the window texture.
 */

#ifndef OPENBOARD_CANVAS_VIEW_HEADER_GUARD
#define OPENBOARD_CANVAS_VIEW_HEADER_GUARD

#include <SDL3/SDL.h>

#include <functional>
#include <string>
#include <vector>

#include "imgui.h"

extern "C" {
#include "VertexDraw.h"
}

#include "document.hpp"
#include "fonts.hpp"

enum class Tool { Select, Hand, Note, Group, Rect, Ellipse, Line };

// Things the canvas asks the application to do
struct CanvasHost {
        std::function<void(const std::string& path)> open_canvas;   // open a .canvas file in a tab
        std::function<std::string()> root_dir;                       // folder shown in the sidebar
        std::function<void(const std::string& msg)> notify;          // short message for the user
};

struct CanvasSettings {
        bool snap_to_grid = true;
        bool wheel_zooms = false;       // false: wheel pans and Ctrl + wheel zooms (like Obsidian)
        bool show_grid = true;
};

class CanvasView {
public:
        bool init(SDL_Renderer* renderer, FontManager* fonts, CanvasHost host);
        void shutdown();

        // Dear ImGui part: input handling, floating tool bars, menus, text editor
        void ui(Document* doc, ImVec2 origin, ImVec2 size, float ui_scale, float px_per_pt, bool keys_enabled);
        // Draws the canvas into the current render target (the window texture)
        void render(Document* doc);

        // Commands (also used by menus and shortcuts of the application)
        void zoom_to_fit(Document* doc, bool selection_only = false, bool animate = true);
        void zoom_by(Document* doc, double factor);
        void reset_zoom(Document* doc);
        void delete_selection(Document* doc);
        void copy_selection(Document* doc, bool cut);
        void paste(Document* doc);
        void duplicate_selection(Document* doc);
        void select_all(Document* doc);
        void bring_to_front(Document* doc, bool front);
        void set_color(Document* doc, const std::string& color);
        void undo(Document* doc);
        void redo(Document* doc);
        void drop_file(Document* doc, const std::string& path, ImVec2 screen);

        void stop_interaction();          // ends editing and dragging (tab switch, close)
        bool is_editing() const { return !m_edit_id.empty(); }
        bool is_busy() const;             // something is animating, being dragged or edited
        bool is_dragging() const;

        Tool tool = Tool::Select;
        CanvasSettings settings;

private:
        // Interaction state
        enum class Drag { None, Pending, Pan, Marquee, Move, Resize, LineEnd, Create, Connect };

        struct Hit {
                enum Kind { None, Item, Edge, Anchor, Handle, GroupLabel } kind = None;
                std::string id;
                Side side = Side::None;   // Anchor
                int handle = -1;          // Handle: 0..7 corners/edges, 8/9 line ends
        };

        SDL_Renderer* m_renderer = nullptr;
        FontManager* m_fonts = nullptr;
        CanvasHost m_host;
        struct VDS_system* m_vds = nullptr;
        struct VDS_shape_batch* m_batch = nullptr;

        // View of the current frame
        Document* m_doc = nullptr;
        ImVec2 m_origin{ 0, 0 }, m_size{ 1, 1 };
        float m_ui_scale = 1.0f, m_ppp = 2.0f;
        bool m_hovered = false;

        // Zoom animation
        bool m_anim = false;
        Camera m_anim_from, m_anim_to;
        Uint64 m_anim_start = 0;

        // Dragging
        Drag m_drag = Drag::None;
        int m_drag_button = 0;
        ImVec2 m_press_screen{ 0, 0 };
        double m_press_wx = 0, m_press_wy = 0;
        double m_cur_wx = 0, m_cur_wy = 0;
        bool m_changed = false;               // checkpoint taken for this drag
        Hit m_press_hit;
        std::vector<std::pair<std::string, Item>> m_drag_start;   // items as they were at the press
        std::string m_resize_id;
        int m_handle = -1;
        Tool m_create_tool = Tool::Select;
        std::string m_connect_from;
        Side m_connect_side = Side::None;
        std::string m_connect_to;
        Side m_connect_to_side = Side::None;
        bool m_space_pan = false;
        std::vector<std::string> m_marquee_base;
        bool m_keys_enabled = true;

        Hit m_hover;

        // Text editing
        std::string m_edit_id;
        std::string m_edit_buf;
        std::string m_edit_before;            // canvas state before editing (for undo)
        int m_edit_focus = 0;

        // Label editing popup (groups and edges)
        std::string m_label_item, m_label_edge;
        std::string m_label_buf;
        bool m_label_open = false;

        // Context menu
        double m_ctx_wx = 0, m_ctx_wy = 0;
        bool m_ctx_open = false;

        // Helpers: coordinates
        double scale() const;   // screen points per world unit
        ImVec2 to_screen(double wx, double wy) const;
        void to_world(ImVec2 s, double& wx, double& wy) const;
        double snap(double v) const;
        bool snapping() const;

        // Helpers: geometry
        Hit hit_test(double wx, double wy);
        bool hit_item(const Item& it, double wx, double wy, double tol) const;
        void edge_geometry(const Edge& e, std::vector<SDL_FPoint>& pts, bool& ok, SDL_FPoint& tip_to,
                           SDL_FPoint& dir_to, SDL_FPoint& tip_from, SDL_FPoint& dir_from);
        Rect group_label_rect(const Item& g);
        Rect selection_bounds(Document* doc) const;

        // Input
        void handle_mouse(Document* doc);
        void handle_keys(Document* doc);
        void begin_drag(Document* doc, int button);
        void update_drag(Document* doc);
        void end_drag(Document* doc);
        void take_checkpoint(Document* doc);
        void update_cursor();
        void apply_resize(Document* doc, double wx, double wy, bool keep_ratio);

        // Editing
        void begin_edit(Document* doc, const std::string& id, bool new_item = false);
        void end_edit(Document* doc);
        void editor_ui(Document* doc);
        void open_label_editor(Document* doc, const std::string& item, const std::string& edge);
        void label_ui(Document* doc);

        // Overlays
        void toolbar_ui(Document* doc);
        void controls_ui(Document* doc);
        void selection_toolbar_ui(Document* doc);
        void context_menu_ui(Document* doc);
        bool color_menu(Document* doc);
        Item* create_item(Document* doc, Tool kind, double x0, double y0, double x1, double y1, bool clicked);

        // Rendering
        void flush();
        void draw_grid(Document* doc);
        void draw_card(Document* doc, Item& it);
        void draw_group(Document* doc, Item& it);
        void draw_shape(Item& it, bool selected);
        void draw_edge(Document* doc, Edge& e);
        void draw_overlays(Document* doc);
        void draw_text(TextLayout& layout, double wx, double wy, SDL_FColor color, const SDL_Rect* clip);
        float K() const;                       // texture pixels per world unit
        float tx(double wx) const;
        float ty(double wy) const;
};

#endif
