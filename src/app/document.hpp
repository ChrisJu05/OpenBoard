/*
 * document.hpp - One open canvas: its file, contents, view, selection and
 * undo history.
 */

#ifndef OPENBOARD_DOCUMENT_HEADER_GUARD
#define OPENBOARD_DOCUMENT_HEADER_GUARD

#include <SDL3/SDL.h>

#include <memory>
#include <string>
#include <unordered_map>
#include <vector>

#include "model.hpp"
#include "textlayout.hpp"

struct Camera {
        double pan_x = 0, pan_y = 0;  // canvas coordinate at the top left corner of the view
        double zoom = 1.0;
};

class Document {
public:
        std::string path;
        Canvas canvas;
        Camera cam;
        bool needs_fit = true;        // zoom to fit when it is shown the first time
        bool dirty = false;
        Uint64 changed_at = 0;        // SDL_GetTicks() of the last change
        SDL_Time saved_mtime = 0;     // modification time after our last load / save
        std::string error;            // last load / save error

        std::vector<std::string> selection;   // selected item ids
        std::string selected_edge;

        bool load();
        bool save();
        void reload_if_changed_on_disk();

        std::string title() const;

        // Call before every change: stores the current state for undo
        void checkpoint();
        // Stores a state taken earlier (canvas_to_json) as the newest undo step
        void push_undo(const std::string& state);
        // Drops the last checkpoint (if the change did not happen after all)
        void drop_checkpoint();
        void mark_changed();
        bool undo();
        bool redo();
        bool can_undo() const { return !m_undo.empty(); }
        bool can_redo() const { return !m_redo.empty(); }

        bool is_selected(const std::string& id) const;
        void select_only(const std::string& id);
        void toggle_selected(const std::string& id);
        void add_selected(const std::string& id);
        void clear_selection();
        void prune_selection();     // removes ids that no longer exist

        // Cached text layouts, by key (item id, "edge:<id>", ...)
        TextLayout& layout(const std::string& key);
        void forget_layouts();

        // Cached contents of files shown in file cards
        const std::string* file_text(const std::string& root, const std::string& rel_path);

private:
        std::vector<std::string> m_undo;
        std::vector<std::string> m_redo;
        std::unordered_map<std::string, std::unique_ptr<TextLayout>> m_layouts;
        struct CachedFile { SDL_Time mtime = 0; Uint64 checked = 0; bool ok = false; std::string text; };
        std::unordered_map<std::string, CachedFile> m_files;

        void restore(const std::string& state);
};

#endif
