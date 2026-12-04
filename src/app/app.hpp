/*
 * app.hpp - The OpenBoard application: window, sidebar with the files of the
 * current folder, tabs with the open canvases, settings and saving.
 */

#ifndef OPENBOARD_APP_HEADER_GUARD
#define OPENBOARD_APP_HEADER_GUARD

#include <map>
#include <memory>
#include <mutex>
#include <set>
#include <string>
#include <vector>

#include "main.hpp"

#include "canvas_view.hpp"
#include "document.hpp"
#include "fonts.hpp"
#include "fs.hpp"

class App {
public:
        bool init(int argc, char** argv);
        void run();
        void shutdown();

        // Called by the folder dialog (from any thread)
        void on_folder_chosen(const char* path);

private:
        // Window and rendering
        struct AplicationWindow m_win;
        bool m_window_ok = false;
        FontManager m_fonts;
        CanvasView m_canvas;
        float m_ui_scale = 1.0f;
        bool m_running = true;
        int m_active_frames = 10;

        // Documents (tabs)
        std::vector<std::unique_ptr<Document>> m_docs;
        int m_active = -1;
        Document* active_doc() { return m_active >= 0 && m_active < (int)m_docs.size() ? m_docs[m_active].get() : nullptr; }

        // Sidebar
        std::string m_root;
        bool m_sidebar = true;
        float m_sidebar_w = 260.0f;
        bool m_show_all = false;
        bool m_sidebar_focused = false;
        std::map<std::string, std::vector<fs::Entry>> m_dirs;
        std::set<std::string> m_expanded;
        Uint64 m_last_scan = 0;
        std::string m_selected_path;
        std::string m_rename_path, m_rename_buf;
        bool m_rename_focus = false;
        std::string m_delete_path;
        bool m_delete_open = false;
        std::string m_new_parent;

        // Folder dialog (its callback may run on another thread)
        std::mutex m_dialog_mutex;
        std::string m_dialog_result;
        bool m_dialog_done = false;

        // Messages
        struct Toast { std::string text; Uint64 time; bool error; };
        std::vector<Toast> m_toasts;

        // Settings
        std::string m_settings_path;
        std::vector<std::string> m_restore_tabs;
        int m_restore_active = 0;

        // Setup
        bool init_imgui_font();
        void apply_scale();
        void load_settings();
        void save_settings();

        // Documents
        void open_canvas(const std::string& path, bool activate = true);
        void close_tab(int index);
        void activate_tab(int index);
        void new_canvas(const std::string& dir);
        void save_doc(Document* doc);
        void save_all();
        void autosave();
        void check_external_changes();

        // Folder
        void set_root(const std::string& dir);
        void open_folder_dialog();
        const std::vector<fs::Entry>& dir_entries(const std::string& dir);
        void rescan();
        void path_renamed(const std::string& from, const std::string& to);
        void path_deleted(const std::string& path);

        // UI
        void frame();
        void process_event(const SDL_Event& ev);
        void ui();
        void ribbon_ui(float x, float w, float h);
        void sidebar_ui(float x, float w, float h);
        void tree_ui(const std::string& dir, int depth);
        bool file_row(const fs::Entry& e, int depth);
        void tabs_ui(float x, float w);
        void empty_state_ui(ImVec2 origin, ImVec2 size);
        void dialogs_ui();
        void toasts_ui();
        void shortcuts();
        void update_title();

        void notify(const std::string& text, bool error = false);
};

#endif
