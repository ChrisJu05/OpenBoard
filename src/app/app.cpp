/*
 * app.cpp - The OpenBoard application: window, sidebar with the files of the
 * current folder, tabs with the open canvases, settings and saving.
 */

#include "app.hpp"

#include <algorithm>
#include <cmath>

#include "icons.hpp"
#include "imgui_internal.h"
#include "json.hpp"
#include "theme.hpp"

static const char* EMPTY_CANVAS = "{\n\t\"nodes\":[],\n\t\"edges\":[]\n}";
static const char* CANVAS_EXT = ".canvas";

/* ------------------------------------------------------------------------
 * Small ImGui helpers
 */
static int str_resize_cb(ImGuiInputTextCallbackData* data)
{
        if (data->EventFlag == ImGuiInputTextFlags_CallbackResize) {
                std::string* s = (std::string*)data->UserData;
                s->resize((size_t)data->BufTextLen);
                data->Buf = s->data();
        }
        return 0;
}

static bool input_string(const char* label, std::string* s, ImGuiInputTextFlags flags = 0)
{
        return ImGui::InputText(label, s->data(), s->capacity() + 1, flags | ImGuiInputTextFlags_CallbackResize,
                                str_resize_cb, s);
}

static std::string ellipsize(const std::string& text, float max_w)
{
        if (ImGui::CalcTextSize(text.c_str()).x <= max_w) return text;
        std::string t = text;
        while (!t.empty()) {
                // drop one UTF-8 character
                do { t.pop_back(); } while (!t.empty() && ((unsigned char)t.back() & 0xC0) == 0x80);
                if (ImGui::CalcTextSize((t + "\xE2\x80\xA6").c_str()).x <= max_w) break;
        }
        return t + "\xE2\x80\xA6";
}

/* ------------------------------------------------------------------------
 * Setup
 */
static std::string find_assets()
{
        std::string base = fs::base_directory();
        std::vector<std::string> candidates = {
                fs::join(base, DEFAULT_ASSETS_FOLDER),
                fs::join(fs::parent(base), DEFAULT_ASSETS_FOLDER),
                fs::join(base, "../Resources/" DEFAULT_ASSETS_FOLDER),
                fs::join(fs::current_directory(), DEFAULT_ASSETS_FOLDER),
                fs::join(fs::parent(fs::current_directory()), DEFAULT_ASSETS_FOLDER),
        };
        for (const auto& c : candidates)
                if (fs::is_directory(c)) return c;
        return candidates[0];
}

bool App::init(int argc, char** argv)
{
        InitWindowStruct(&m_win);

        if (!SDL_Init(SDL_INIT_VIDEO)) {
                SDL_Log("ERROR: Failed to Initialize SDL3: %s", SDL_GetError());
                return false;
        }
        if (!TTF_Init()) {
                SDL_Log("ERROR: Failed to Initialize SDL_ttf: %s", SDL_GetError());
                return false;
        }
        SDL_SetAppMetadata(APP_METADATA_APPNAME, APP_METADATA_VERSION, APP_METADATA_APPIDENTIFYER);
        SDL_Log("OpenBoard %s, SDL %d (%s), SDL_ttf %d", APP_METADATA_VERSION, SDL_GetVersion(), SDL_GetRevision(),
                TTF_Version());
        IMGUI_CHECKVERSION();

        std::string assets = find_assets();
        if (!m_fonts.init(assets)) {
                SDL_ShowSimpleMessageBox(SDL_MESSAGEBOX_ERROR, "OpenBoard",
                                         ("The fonts were not found in \"" + assets + "\".\n"
                                          "Keep the assets folder next to the executable.").c_str(), nullptr);
                return false;
        }

        std::string pref = fs::pref_directory();
        m_settings_path = pref.empty() ? "" : fs::join(pref, "settings.json");
        load_settings();

        // Window (vsync on). The window texture is twice the window size:
        // everything drawn into it is anti aliased when it is scaled down.
        if (!SetUpDefaultWidow(&m_win, APP_METADATA_APPNAME, DEFAULT_WINDOW_WIDTH, DEFAULT_WINDOW_HIGHT, false, 1)) {
                SDL_Log("ERROR: Failed to set up the window.");
                return false;
        }
        m_window_ok = true;
        SDL_SetWindowMinimumSize(m_win.ptr_window, 640, 400);
        m_win.background_color = SDL_Color{ 0x1e, 0x1e, 0x1e, 0xff };

        ImGui::SetCurrentContext(m_win.ImGUI_context);
        ImGuiIO& io = ImGui::GetIO();
        ImGui::GetCurrentContext()->ConfigNavWindowingKeyNext = 0;   // Ctrl+Tab switches tabs, not ImGui windows
        ImGui::GetCurrentContext()->ConfigNavWindowingKeyPrev = 0;
        io.ConfigWindowsMoveFromTitleBarOnly = true;
        if (!init_imgui_font()) return false;
        apply_scale();

        m_fonts.set_renderer(m_win.ptr_renderer);

        CanvasHost host;
        host.open_canvas = [this](const std::string& p) { open_canvas(p); };
        host.root_dir = [this]() { return m_root; };
        host.notify = [this](const std::string& m) { notify(m); };
        if (!m_canvas.init(m_win.ptr_renderer, &m_fonts, host)) {
                SDL_Log("ERROR: Failed to set up the canvas view.");
                return false;
        }

        // Folder: command line, else the folder used last time, else the working directory
        std::string arg = argc > 1 ? fs::normalize(argv[1]) : "";
        std::string open_file;
        if (!arg.empty() && fs::is_directory(arg)) {
                m_root = arg;
                m_restore_tabs.clear();
        } else if (!arg.empty() && fs::exists(arg)) {
                m_root = fs::parent(arg).empty() ? fs::current_directory() : fs::parent(arg);
                open_file = arg;
                m_restore_tabs.clear();
        } else if (!arg.empty() && fs::extension(arg) == CANVAS_EXT) {
                // A new canvas from the command line
                if (fs::write_file(arg, EMPTY_CANVAS)) {
                        m_root = fs::parent(arg).empty() ? fs::current_directory() : fs::parent(arg);
                        open_file = arg;
                        m_restore_tabs.clear();
                }
        }
        if (m_root.empty() || !fs::is_directory(m_root)) m_root = fs::current_directory();
        // Relative paths of the command line
        if (!open_file.empty() && open_file.find('/') == std::string::npos) open_file = fs::join(m_root, open_file);
        set_root(m_root);

        for (const auto& t : m_restore_tabs)
                if (fs::exists(t)) open_canvas(t, false);
        if (!m_docs.empty()) activate_tab(SDL_clamp(m_restore_active, 0, (int)m_docs.size() - 1));
        if (!open_file.empty()) open_canvas(open_file);
        update_title();
        return true;
}

bool App::init_imgui_font()
{
        ImGuiIO& io = ImGui::GetIO();
        ImFontConfig cfg;
        cfg.FontDataOwnedByAtlas = false;   // the data belongs to the FontManager
        SDL_strlcpy(cfg.Name, "Noto Sans", sizeof(cfg.Name));
        ImFont* font = io.Fonts->AddFontFromMemoryTTF((void*)m_fonts.sans_data(), (int)m_fonts.sans_size(),
                                                      DEFAULT_UI_FONT_SIZE, &cfg);
        if (!font) {
                SDL_Log("ERROR: Dear ImGui could not load the UI font.");
                return false;
        }
        io.FontDefault = font;
        return true;
}

void App::apply_scale()
{
        float density = SDL_GetWindowPixelDensity(m_win.ptr_window);
        float display = SDL_GetWindowDisplayScale(m_win.ptr_window);
        float s = (density > 0 && display > 0) ? display / density : 1.0f;
        if (s <= 0.25f || s > 8.0f) s = 1.0f;
        m_ui_scale = s;
        theme::apply_imgui_style(s);
        ImGui::GetStyle().FontSizeBase = DEFAULT_UI_FONT_SIZE;
}

void App::shutdown()
{
        if (m_window_ok) {
                m_canvas.stop_interaction();
                save_all();
                save_settings();
        }
        m_docs.clear();   // their text layouts hold textures of the renderer
        m_canvas.shutdown();
        DestroyAplicationWindow_stack(&m_win);
        m_fonts.shutdown();
        TTF_Quit();
        SDL_Quit();
}

/* ------------------------------------------------------------------------
 * Settings
 */
void App::load_settings()
{
        if (m_settings_path.empty()) return;
        std::string text;
        json::Value v;
        if (!fs::read_file(m_settings_path, text) || !json::parse(text, v) || !v.is_object()) return;
        m_root = v.get_string("root");
        m_sidebar = v.get_bool("sidebar", true);
        m_sidebar_w = (float)SDL_clamp(v.get_number("sidebarWidth", 260), 160.0, 600.0);
        m_show_all = v.get_bool("showAllFiles", false);
        m_canvas.settings.snap_to_grid = v.get_bool("snapToGrid", true);
        m_canvas.settings.wheel_zooms = v.get_bool("wheelZooms", false);
        m_canvas.settings.show_grid = v.get_bool("showGrid", true);
        m_restore_active = (int)v.get_number("activeTab", 0);
        if (const json::Value* tabs = v.find("tabs"))
                for (const auto& t : tabs->arr)
                        if (t.is_string()) m_restore_tabs.push_back(t.str);
        if (const json::Value* exp = v.find("expanded"))
                for (const auto& t : exp->arr)
                        if (t.is_string()) m_expanded.insert(t.str);
}

void App::save_settings()
{
        if (m_settings_path.empty()) return;
        using json::Value;
        Value v = Value::make_object();
        v.set("root", Value::make_string(m_root));
        v.set("sidebar", Value::make_bool(m_sidebar));
        v.set("sidebarWidth", Value::make_number(std::round(m_sidebar_w)));
        v.set("showAllFiles", Value::make_bool(m_show_all));
        v.set("snapToGrid", Value::make_bool(m_canvas.settings.snap_to_grid));
        v.set("wheelZooms", Value::make_bool(m_canvas.settings.wheel_zooms));
        v.set("showGrid", Value::make_bool(m_canvas.settings.show_grid));
        Value tabs = Value::make_array();
        for (const auto& d : m_docs) tabs.arr.push_back(Value::make_string(d->path));
        v.set("tabs", tabs);
        v.set("activeTab", Value::make_number(m_active));
        Value exp = Value::make_array();
        for (const auto& e : m_expanded)
                if (fs::is_inside(e, m_root)) exp.arr.push_back(Value::make_string(e));
        v.set("expanded", exp);
        fs::write_file(m_settings_path, json::write_compact(v));
}

/* ------------------------------------------------------------------------
 * Documents
 */
void App::open_canvas(const std::string& path_in, bool activate)
{
        std::string path = fs::normalize(path_in);
        for (size_t i = 0; i < m_docs.size(); i++) {
                if (m_docs[i]->path == path) {
                        if (activate) activate_tab((int)i);
                        return;
                }
        }
        auto doc = std::make_unique<Document>();
        doc->path = path;
        if (!doc->load()) {
                notify(fs::file_name(path) + ": " + doc->error, true);
                return;
        }
        m_docs.push_back(std::move(doc));
        if (activate || m_active < 0) activate_tab((int)m_docs.size() - 1);
}

void App::activate_tab(int index)
{
        if (index < 0 || index >= (int)m_docs.size()) return;
        if (index != m_active) m_canvas.stop_interaction();
        m_active = index;
        m_selected_path = m_docs[index]->path;
        // Show the file in the sidebar
        for (std::string p = fs::parent(m_docs[index]->path); fs::is_inside(p, m_root) && p != m_root; p = fs::parent(p))
                m_expanded.insert(p);
        update_title();
}

void App::close_tab(int index)
{
        if (index < 0 || index >= (int)m_docs.size()) return;
        if (index == m_active) m_canvas.stop_interaction();
        Document* doc = m_docs[index].get();
        if (doc->dirty) save_doc(doc);
        m_docs.erase(m_docs.begin() + index);
        if (m_active > index || m_active >= (int)m_docs.size()) m_active--;
        if (m_active < 0 && !m_docs.empty()) m_active = 0;
        if (m_active >= 0) activate_tab(m_active);
        update_title();
}

void App::new_canvas(const std::string& dir_in)
{
        std::string dir = dir_in.empty() ? m_root : dir_in;
        std::string path = fs::unique_path(dir, "Untitled", CANVAS_EXT);
        if (!fs::write_file(path, EMPTY_CANVAS)) {
                notify(std::string("Could not create the canvas: ") + SDL_GetError(), true);
                return;
        }
        m_dirs.erase(dir);
        if (dir != m_root) m_expanded.insert(dir);
        open_canvas(path);
        // Let the user name it right away
        if (m_sidebar) {
                m_rename_path = path;
                m_rename_buf = fs::stem(path);
                m_rename_focus = true;
        }
}

void App::save_doc(Document* doc)
{
        if (!doc) return;
        if (!doc->save()) notify(doc->title() + ": " + doc->error, true);
}

void App::save_all()
{
        for (auto& d : m_docs)
                if (d->dirty) save_doc(d.get());
}

void App::autosave()
{
        Uint64 now = SDL_GetTicks();
        for (auto& d : m_docs) {
                if (!d->dirty || now - d->changed_at < 1200) continue;
                if (d.get() == active_doc() && m_canvas.is_dragging()) continue;
                save_doc(d.get());
        }
}

void App::check_external_changes()
{
        for (auto& d : m_docs) {
                if (d.get() == active_doc() && m_canvas.is_busy()) continue;
                d->reload_if_changed_on_disk();
        }
}

void App::update_title()
{
        if (!m_window_ok) return;
        Document* d = active_doc();
        std::string t = d ? d->title() + " - OpenBoard" : "OpenBoard";
        SDL_SetWindowTitle(m_win.ptr_window, t.c_str());
}

void App::notify(const std::string& text, bool error)
{
        SDL_Log("%s%s", error ? "ERROR: " : "", text.c_str());
        m_toasts.push_back({ text, SDL_GetTicks(), error });
        if (m_toasts.size() > 5) m_toasts.erase(m_toasts.begin());
        m_active_frames = 30;
}

/* ------------------------------------------------------------------------
 * Folder
 */
void App::set_root(const std::string& dir)
{
        m_root = fs::normalize(dir);
        m_dirs.clear();
        m_last_scan = SDL_GetTicks();
}

static void SDLCALL folder_dialog_cb(void* userdata, const char* const* filelist, int filter)
{
        (void)filter;
        // This may run on another thread: the main loop picks the result up
        ((App*)userdata)->on_folder_chosen(filelist && filelist[0] ? filelist[0] : nullptr);
}

void App::on_folder_chosen(const char* path)
{
        std::lock_guard<std::mutex> lock(m_dialog_mutex);
        m_dialog_result = path ? path : "";
        m_dialog_done = true;
}

void App::open_folder_dialog()
{
        SDL_ShowOpenFolderDialog(folder_dialog_cb, this, m_win.ptr_window, m_root.c_str(), false);
}

const std::vector<fs::Entry>& App::dir_entries(const std::string& dir)
{
        auto it = m_dirs.find(dir);
        if (it != m_dirs.end()) return it->second;
        std::vector<fs::Entry> all, shown;
        fs::list_directory(dir, all);
        for (auto& e : all) {
                if (!m_show_all) {
                        if (!e.name.empty() && e.name[0] == '.') continue;
                        if (!e.is_dir && fs::extension(e.name) != CANVAS_EXT) continue;
                }
                if (fs::extension(e.name) == ".tmp" && !e.is_dir) continue;
                shown.push_back(std::move(e));
        }
        return m_dirs[dir] = std::move(shown);
}

void App::rescan()
{
        m_dirs.clear();
        m_last_scan = SDL_GetTicks();
}

void App::path_renamed(const std::string& from, const std::string& to)
{
        for (auto& d : m_docs) {
                if (d->path == from) d->path = to;
                else if (fs::is_inside(d->path, from)) d->path = to + d->path.substr(from.size());
        }
        std::set<std::string> expanded;
        for (const auto& e : m_expanded)
                expanded.insert(fs::is_inside(e, from) ? to + e.substr(from.size()) : e);
        m_expanded = expanded;
        if (m_selected_path == from) m_selected_path = to;
        rescan();
        update_title();
}

void App::path_deleted(const std::string& path)
{
        for (int i = (int)m_docs.size() - 1; i >= 0; i--) {
                if (fs::is_inside(m_docs[i]->path, path)) {
                        m_docs[i]->dirty = false;   // do not save it again
                        close_tab(i);
                }
        }
        rescan();
}

/* ------------------------------------------------------------------------
 * Ribbon (the narrow bar on the very left, like in Obsidian)
 */
void App::ribbon_ui(float x, float w, float h)
{
        float s = m_ui_scale;
        ImGui::SetNextWindowPos(ImVec2(x, 0));
        ImGui::SetNextWindowSize(ImVec2(w, h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(6 * s, 8 * s));
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 6 * s));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::Begin("##ribbon", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                                  ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        float bs = w - 12 * s;
        if (icon_button("sidebar", Icon::Sidebar, bs, false, m_sidebar ? "Hide file list  (Ctrl + B)" : "Show file list  (Ctrl + B)"))
                m_sidebar = !m_sidebar;
        if (icon_button("newcanvas", Icon::FilePlus, bs, false, "New canvas  (Ctrl + N)")) new_canvas("");
        if (icon_button("openfolder", Icon::FolderOpen, bs, false, "Open folder  (Ctrl + O)")) open_folder_dialog();

        ImGui::SetCursorPosY(h - bs - 10 * s);
        if (icon_button("about", Icon::Help, bs, false, nullptr)) ImGui::OpenPopup("##about");
        if (ImGui::IsItemHovered() && !ImGui::IsPopupOpen("##about")) ImGui::SetTooltip("About OpenBoard");
        if (ImGui::BeginPopup("##about")) {
                ImGui::Text("OpenBoard %s", APP_METADATA_VERSION);
                ImGui::TextDisabled("A canvas app in the spirit of Obsidian Canvas.");
                ImGui::TextDisabled("Built on FrameworkSDL (SDL3, SDL3_ttf, Dear ImGui).");
                ImGui::Separator();
                ImGui::TextDisabled("Canvases are JSON Canvas files (.canvas).");
                ImGui::TextDisabled("Settings: %s", m_settings_path.c_str());
                ImGui::EndPopup();
        }
        // Right border
        ImGui::GetWindowDrawList()->AddLine(ImVec2(x + w - 1, 0), ImVec2(x + w - 1, h), theme::im(theme::border));
        ImGui::End();
        ImGui::PopStyleVar(3);
}

/* ------------------------------------------------------------------------
 * Sidebar: files of the current folder
 */
static std::string g_ctx_path;
static bool g_ctx_dir = false;
static bool g_ctx_request = false;   // opened where the popup is begun (same ID stack)

bool App::file_row(const fs::Entry& e, int depth)
{
        float s = m_ui_scale;
        float row_h = 26 * s;
        ImVec2 pos = ImGui::GetCursorScreenPos();
        float w = ImGui::GetContentRegionAvail().x;
        float indent = (8 + depth * 16) * s;
        bool is_canvas = !e.is_dir && fs::extension(e.name) == CANVAS_EXT;
        bool expanded = e.is_dir && m_expanded.count(e.path);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Inline rename
        if (m_rename_path == e.path) {
                ImGui::SetCursorScreenPos(ImVec2(pos.x + indent + 18 * s, pos.y + 1 * s));
                ImGui::SetNextItemWidth(w - indent - 22 * s);
                if (m_rename_focus) {
                        ImGui::SetKeyboardFocusHere();
                        m_rename_focus = false;
                }
                ImGui::PushStyleVar(ImGuiStyleVar_FramePadding, ImVec2(5 * s, 3 * s));
                bool enter = input_string("##rename", &m_rename_buf,
                                          ImGuiInputTextFlags_EnterReturnsTrue | ImGuiInputTextFlags_AutoSelectAll);
                bool cancel = ImGui::IsItemActive() && ImGui::IsKeyPressed(ImGuiKey_Escape);
                bool done = enter || (ImGui::IsItemDeactivated() && !cancel);
                ImGui::PopStyleVar();
                if (cancel) {
                        m_rename_path.clear();
                } else if (done) {
                        std::string name = m_rename_buf;
                        while (!name.empty() && name.back() == ' ') name.pop_back();
                        if (is_canvas && fs::extension(name) != CANVAS_EXT) name += CANVAS_EXT;
                        std::string target = fs::join(fs::parent(e.path), name);
                        if (target != e.path) {
                                if (!fs::valid_file_name(name)) notify("\"" + name + "\" is not a valid file name.", true);
                                else if (!fs::rename(e.path, target)) notify(std::string("Rename failed: ") + SDL_GetError(), true);
                                else path_renamed(e.path, target);
                        }
                        m_rename_path.clear();
                }
                ImGui::SetCursorScreenPos(ImVec2(pos.x, pos.y + row_h));
                return false;
        }

        ImGui::PushID(e.path.c_str());
        ImGui::InvisibleButton("##row", ImVec2(w, row_h), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonRight);
        bool hovered = ImGui::IsItemHovered();
        bool clicked = ImGui::IsItemClicked(ImGuiMouseButton_Left);
        if (ImGui::IsItemClicked(ImGuiMouseButton_Right)) {
                g_ctx_path = e.path;
                g_ctx_dir = e.is_dir;
                g_ctx_request = true;
        }
        // Files can be dragged onto the canvas
        if (!e.is_dir && ImGui::BeginDragDropSource()) {
                ImGui::SetDragDropPayload("OB_FILE", e.path.data(), e.path.size());
                ImGui::Text("%s", e.name.c_str());
                ImGui::EndDragDropSource();
        }
        if (clicked) {
                m_selected_path = e.path;
                if (e.is_dir) {
                        if (expanded) m_expanded.erase(e.path);
                        else m_expanded.insert(e.path);
                        m_dirs.erase(e.path);
                } else if (is_canvas) {
                        open_canvas(e.path);
                }
        }

        Document* d = active_doc();
        bool active = d && d->path == e.path;
        if (active || hovered) {
                ImVec2 a(pos.x + 4 * s, pos.y), b(pos.x + w - 4 * s, pos.y + row_h);
                dl->AddRectFilled(a, b, theme::im(active ? theme::bg_modifier_active : theme::bg_modifier_hover), 5 * s);
        }
        float cy = pos.y + row_h / 2;
        SDL_FColor fg = active ? theme::text_normal : (is_canvas || e.is_dir ? theme::text_muted : theme::text_faint);
        if (hovered) fg = theme::text_normal;
        if (e.is_dir)
                draw_icon(dl, expanded ? Icon::ChevronDown : Icon::ChevronRight, ImVec2(pos.x + indent + 5 * s, cy), 13 * s,
                          theme::im(theme::text_faint));
        float tx = pos.x + indent + 16 * s;
        std::string label = is_canvas ? fs::stem(e.name) : e.name;
        float max_w = pos.x + w - 10 * s - tx;
        bool dirty = false;
        for (auto& doc : m_docs)
                if (doc->path == e.path && doc->dirty) dirty = true;
        dl->AddText(ImVec2(tx, cy - ImGui::GetFontSize() / 2), theme::im(fg), ellipsize(label, max_w - (dirty ? 12 * s : 0)).c_str());
        if (dirty) dl->AddCircleFilled(ImVec2(pos.x + w - 14 * s, cy), 3 * s, theme::im(theme::text_faint));
        if (hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal) && !e.is_dir)
                ImGui::SetTooltip("%s", e.name.c_str());
        ImGui::PopID();
        return expanded;
}

void App::tree_ui(const std::string& dir, int depth)
{
        const std::vector<fs::Entry> entries = dir_entries(dir);   // copy: renaming changes the cache
        for (const auto& e : entries) {
                bool expanded = file_row(e, depth);
                if (e.is_dir && expanded && depth < 32) tree_ui(e.path, depth + 1);
        }
}

void App::sidebar_ui(float x, float w, float h)
{
        float s = m_ui_scale;
        float header_h = 40 * s;
        ImGui::SetNextWindowPos(ImVec2(x, 0));
        ImGui::SetNextWindowSize(ImVec2(w, h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(2 * s, 0));
        ImGui::Begin("##sidebar", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove |
                                                   ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoBringToFrontOnFocus);
        m_sidebar_focused = ImGui::IsWindowFocused(ImGuiFocusedFlags_RootAndChildWindows);
        ImDrawList* dl = ImGui::GetWindowDrawList();

        // Header buttons
        float bs = 28 * s;
        std::string target_dir = m_root;
        if (!m_selected_path.empty() && fs::is_inside(m_selected_path, m_root)) {
                target_dir = fs::is_directory(m_selected_path) ? m_selected_path : fs::parent(m_selected_path);
        }
        float total = bs * 5 + 2 * s * 4;
        ImGui::SetCursorPos(ImVec2((w - total) / 2, (header_h - bs) / 2));
        if (icon_button("hnew", Icon::FilePlus, bs, false, "New canvas")) new_canvas(target_dir);
        ImGui::SameLine();
        if (icon_button("hfolder", Icon::FolderPlus, bs, false, "New folder")) {
                std::string p = fs::unique_path(target_dir, "Untitled", "");
                if (fs::make_directory(p)) {
                        if (target_dir != m_root) m_expanded.insert(target_dir);
                        rescan();
                        m_rename_path = p;
                        m_rename_buf = fs::file_name(p);
                        m_rename_focus = true;
                } else {
                        notify(std::string("Could not create the folder: ") + SDL_GetError(), true);
                }
        }
        ImGui::SameLine();
        if (icon_button("hopen", Icon::FolderOpen, bs, false, "Open another folder")) open_folder_dialog();
        ImGui::SameLine();
        if (icon_button("hall", Icon::Eye, bs, m_show_all, m_show_all ? "Show only canvases" : "Show all files")) {
                m_show_all = !m_show_all;
                rescan();
        }
        ImGui::SameLine();
        if (icon_button("hrefresh", Icon::Refresh, bs, false, "Reload the file list")) rescan();

        // Folder name
        ImGui::SetCursorPos(ImVec2(0, header_h));
        ImVec2 p = ImGui::GetCursorScreenPos();
        dl->AddLine(ImVec2(p.x, p.y), ImVec2(p.x + w, p.y), theme::im(theme::border));
        std::string root_name = fs::file_name(m_root);
        if (root_name.empty()) root_name = m_root;
        ImGui::SetCursorPos(ImVec2(14 * s, header_h + 10 * s));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::text_normal));
        ImGui::PushFont(nullptr, DEFAULT_UI_FONT_SIZE * 1.05f);
        ImGui::TextUnformatted(ellipsize(root_name, w - 28 * s).c_str());
        ImGui::PopFont();
        ImGui::PopStyleColor();
        if (ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", m_root.c_str());
        ImGui::SetCursorPosY(ImGui::GetCursorPosY() + 6 * s);

        // Tree
        ImGui::BeginChild("##tree", ImVec2(w, 0), ImGuiChildFlags_None, ImGuiWindowFlags_None);
        const auto& root_entries = dir_entries(m_root);
        tree_ui(m_root, 0);
        if (root_entries.empty()) {
                ImGui::SetCursorPosX(14 * s);
                ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::text_faint));
                ImGui::PushTextWrapPos(w - 14 * s);
                ImGui::TextUnformatted(m_show_all ? "This folder is empty." : "No canvases in this folder yet.");
                ImGui::PopTextWrapPos();
                ImGui::PopStyleColor();
        }
        // Empty area: context menu for the root folder
        ImGui::Dummy(ImVec2(w, 40 * s));
        if (ImGui::IsWindowHovered() && ImGui::IsMouseClicked(ImGuiMouseButton_Right) && !ImGui::IsAnyItemHovered()) {
                g_ctx_path = m_root;
                g_ctx_dir = true;
                g_ctx_request = true;
        }
        if (g_ctx_request) {
                g_ctx_request = false;
                ImGui::OpenPopup("##file_ctx");
        }

        if (ImGui::BeginPopup("##file_ctx")) {
                std::string path = g_ctx_path;
                bool is_root = path == m_root;
                if (g_ctx_dir) {
                        if (ImGui::MenuItem("New canvas")) new_canvas(path);
                        if (ImGui::MenuItem("New folder")) {
                                std::string np = fs::unique_path(path, "Untitled", "");
                                if (fs::make_directory(np)) {
                                        if (!is_root) m_expanded.insert(path);
                                        rescan();
                                        m_rename_path = np;
                                        m_rename_buf = fs::file_name(np);
                                        m_rename_focus = true;
                                }
                        }
                        if (!is_root && ImGui::MenuItem("Open as root folder")) set_root(path);
                } else {
                        if (fs::extension(path) == CANVAS_EXT && ImGui::MenuItem("Open")) open_canvas(path);
                        if (fs::extension(path) == CANVAS_EXT && ImGui::MenuItem("Duplicate")) {
                                std::string copy = fs::unique_path(fs::parent(path), fs::stem(path) + " copy", CANVAS_EXT);
                                for (auto& d : m_docs)
                                        if (d->path == path && d->dirty) save_doc(d.get());
                                if (fs::copy_file(path, copy)) rescan();
                                else notify(std::string("Could not duplicate: ") + SDL_GetError(), true);
                        }
                }
                if (!is_root) {
                        if (ImGui::MenuItem("Rename")) {
                                m_rename_path = path;
                                bool canvas = !g_ctx_dir && fs::extension(path) == CANVAS_EXT;
                                m_rename_buf = canvas ? fs::stem(path) : fs::file_name(path);
                                m_rename_focus = true;
                        }
                        ImGui::Separator();
                        ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::error));
                        if (ImGui::MenuItem("Delete")) {
                                m_delete_path = path;
                                m_delete_open = true;
                        }
                        ImGui::PopStyleColor();
                }
                if (is_root) {
                        ImGui::Separator();
                        if (ImGui::MenuItem("Open another folder...")) open_folder_dialog();
                }
                ImGui::EndPopup();
        }
        ImGui::EndChild();
        ImGui::End();
        ImGui::PopStyleVar(3);

        // Splitter to change the width
        ImGui::SetNextWindowPos(ImVec2(x + w - 3 * s, 0));
        ImGui::SetNextWindowSize(ImVec2(6 * s, h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::Begin("##splitter", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoBackground |
                                                    ImGuiWindowFlags_NoSavedSettings);
        ImGui::InvisibleButton("##split", ImVec2(6 * s, h));
        bool hot = ImGui::IsItemHovered() || ImGui::IsItemActive();
        if (hot) ImGui::SetMouseCursor(ImGuiMouseCursor_ResizeEW);
        if (ImGui::IsItemActive()) m_sidebar_w = SDL_clamp(m_sidebar_w + ImGui::GetIO().MouseDelta.x / s, 160.0f, 600.0f);
        ImGui::GetWindowDrawList()->AddLine(ImVec2(x + w - 0.5f, 0), ImVec2(x + w - 0.5f, h),
                                            theme::im(hot ? theme::accent : theme::border), hot ? 2.0f * s : 1.0f);
        ImGui::End();
        ImGui::PopStyleVar();
}

/* ------------------------------------------------------------------------
 * Tabs
 */
void App::tabs_ui(float x, float w)
{
        float s = m_ui_scale;
        float h = 40 * s;
        ImGui::SetNextWindowPos(ImVec2(x, 0));
        ImGui::SetNextWindowSize(ImVec2(w, h));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(0, 0));
        ImGui::PushStyleVar(ImGuiStyleVar_WindowRounding, 0.0f);
        ImGui::PushStyleVar(ImGuiStyleVar_ItemSpacing, ImVec2(0, 0));
        ImGui::Begin("##tabs", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoMove | ImGuiWindowFlags_NoSavedSettings |
                                                ImGuiWindowFlags_NoBringToFrontOnFocus);
        ImDrawList* dl = ImGui::GetWindowDrawList();
        dl->AddLine(ImVec2(x, h - 0.5f), ImVec2(x + w, h - 0.5f), theme::im(theme::border));

        float pad = 8 * s;
        float plus_w = 34 * s;
        float avail = w - 2 * pad - plus_w;
        int n = (int)m_docs.size();
        float tab_w = n ? SDL_clamp(avail / n, 60 * s, 220 * s) : 0;
        float top = 6 * s;
        int close_index = -1;
        int swap_from = -1, swap_to = -1;

        for (int i = 0; i < n; i++) {
                Document* d = m_docs[i].get();
                ImVec2 a(x + pad + i * tab_w, top), b(a.x + tab_w, h);
                if (a.x > x + w - plus_w) break;
                ImGui::SetCursorScreenPos(a);
                ImGui::PushID(i);
                ImGui::SetNextItemAllowOverlap();
                ImGui::InvisibleButton("##tab", ImVec2(tab_w, h - top), ImGuiButtonFlags_MouseButtonLeft | ImGuiButtonFlags_MouseButtonMiddle);
                bool hovered = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked(ImGuiMouseButton_Left)) activate_tab(i);
                if (ImGui::IsItemClicked(ImGuiMouseButton_Middle)) close_index = i;
                if (hovered && ImGui::IsItemHovered(ImGuiHoveredFlags_DelayNormal)) ImGui::SetTooltip("%s", d->path.c_str());
                // Reorder by dragging
                if (ImGui::IsItemActive() && ImGui::IsMouseDragging(ImGuiMouseButton_Left)) {
                        float mx = ImGui::GetIO().MousePos.x;
                        if (i > 0 && mx < a.x - tab_w * 0.1f) { swap_from = i; swap_to = i - 1; }
                        if (i + 1 < n && mx > b.x + tab_w * 0.1f) { swap_from = i; swap_to = i + 1; }
                }

                bool active = i == m_active;
                if (active) {
                        dl->AddRectFilled(a, b, theme::im(theme::bg_primary), 7 * s, ImDrawFlags_RoundCornersTop);
                        dl->AddRect(a, ImVec2(b.x, b.y + 4 * s), theme::im(theme::border), 7 * s, ImDrawFlags_RoundCornersTop);
                        dl->AddRectFilled(ImVec2(a.x + 1, h - 1.5f), ImVec2(b.x - 1, h + 1), theme::im(theme::bg_primary));
                } else {
                        if (hovered)
                                dl->AddRectFilled(ImVec2(a.x + 3 * s, a.y + 3 * s), ImVec2(b.x - 3 * s, b.y - 4 * s),
                                                  theme::im(theme::bg_modifier_hover), 5 * s);
                        else if (i + 1 != m_active && i + 1 < n)
                                dl->AddLine(ImVec2(b.x, a.y + 9 * s), ImVec2(b.x, b.y - 9 * s), theme::im(theme::border_strong));
                }

                float cy = (a.y + b.y) / 2;
                draw_icon(dl, Icon::Canvas, ImVec2(a.x + 18 * s, cy), 14 * s, theme::im(active ? theme::text_muted : theme::text_faint));
                float text_x = a.x + 32 * s;
                float close_x = b.x - 16 * s;
                std::string title = ellipsize(d->title(), close_x - 10 * s - text_x);
                dl->AddText(ImVec2(text_x, cy - ImGui::GetFontSize() / 2),
                            theme::im(active || hovered ? theme::text_normal : theme::text_muted), title.c_str());

                // Close button (a dot while there are unsaved changes)
                ImGui::SetCursorScreenPos(ImVec2(close_x - 9 * s, cy - 9 * s));
                ImGui::InvisibleButton("##close", ImVec2(18 * s, 18 * s));
                bool close_hot = ImGui::IsItemHovered();
                if (ImGui::IsItemClicked()) close_index = i;
                if (close_hot) dl->AddRectFilled(ImVec2(close_x - 9 * s, cy - 9 * s), ImVec2(close_x + 9 * s, cy + 9 * s),
                                                 theme::im(theme::bg_modifier_active), 4 * s);
                if (d->dirty && !close_hot && !hovered)
                        dl->AddCircleFilled(ImVec2(close_x, cy), 3.5f * s, theme::im(theme::text_muted));
                else if (active || hovered || close_hot)
                        draw_icon(dl, Icon::Close, ImVec2(close_x, cy), 13 * s, theme::im(close_hot ? theme::text_normal : theme::text_muted));
                ImGui::PopID();
        }

        // New tab
        float px = x + pad + n * tab_w + 4 * s;
        px = std::min(px, x + w - plus_w);
        ImGui::SetCursorScreenPos(ImVec2(px, top + 3 * s));
        if (icon_button("newtab", Icon::Plus, 26 * s, false, "New canvas  (Ctrl + N)")) new_canvas("");

        ImGui::End();
        ImGui::PopStyleVar(3);

        if (swap_from >= 0) {
                std::swap(m_docs[swap_from], m_docs[swap_to]);
                if (m_active == swap_from) m_active = swap_to;
                else if (m_active == swap_to) m_active = swap_from;
        }
        if (close_index >= 0) close_tab(close_index);
}

void App::empty_state_ui(ImVec2 origin, ImVec2 size)
{
        float s = m_ui_scale;
        ImGui::SetNextWindowPos(ImVec2(origin.x + size.x / 2, origin.y + size.y / 2), ImGuiCond_Always, ImVec2(0.5f, 0.5f));
        ImGui::Begin("##empty", nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_NoBackground | ImGuiWindowFlags_NoMove |
                                                 ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings);
        ImGui::PushFont(nullptr, DEFAULT_UI_FONT_SIZE * 1.6f);
        ImGui::TextColored(theme::im4(theme::text_muted), "No canvas is open");
        ImGui::PopFont();
        ImGui::Dummy(ImVec2(0, 8 * s));
        ImGui::PushStyleColor(ImGuiCol_Button, ImVec4(0, 0, 0, 0));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::im4(theme::bg_modifier_hover));
        ImGui::PushStyleColor(ImGuiCol_Text, theme::im4(theme::text_accent));
        if (ImGui::Button("Create a new canvas  (Ctrl + N)")) new_canvas("");
        if (ImGui::Button("Open another folder  (Ctrl + O)")) open_folder_dialog();
        if (!m_sidebar && ImGui::Button("Show the file list  (Ctrl + B)")) m_sidebar = true;
        ImGui::PopStyleColor(3);
        ImGui::End();
}

void App::dialogs_ui()
{
        if (m_delete_open) {
                ImGui::OpenPopup("Delete?");
                m_delete_open = false;
        }
        ImGuiViewport* vp = ImGui::GetMainViewport();
        ImGui::SetNextWindowPos(vp->GetCenter(), ImGuiCond_Appearing, ImVec2(0.5f, 0.5f));
        if (ImGui::BeginPopupModal("Delete?", nullptr, ImGuiWindowFlags_AlwaysAutoResize | ImGuiWindowFlags_NoSavedSettings)) {
                bool dir = fs::is_directory(m_delete_path);
                ImGui::Text("Delete \"%s\"%s?", fs::file_name(m_delete_path).c_str(), dir ? " and everything in it" : "");
                ImGui::TextDisabled("This cannot be undone.");
                ImGui::Dummy(ImVec2(0, 6 * m_ui_scale));
                ImGui::PushStyleColor(ImGuiCol_Button, theme::im4(theme::rgb(0xb0, 0x30, 0x36)));
                ImGui::PushStyleColor(ImGuiCol_ButtonHovered, theme::im4(theme::rgb(0xd0, 0x3a, 0x40)));
                if (ImGui::Button("Delete")) {
                        path_deleted(m_delete_path);
                        if (!fs::remove_recursive(m_delete_path)) notify(std::string("Delete failed: ") + SDL_GetError(), true);
                        rescan();
                        ImGui::CloseCurrentPopup();
                }
                ImGui::PopStyleColor(2);
                ImGui::SameLine();
                if (ImGui::Button("Cancel") || ImGui::IsKeyPressed(ImGuiKey_Escape)) ImGui::CloseCurrentPopup();
                ImGui::EndPopup();
        }
}

void App::toasts_ui()
{
        Uint64 now = SDL_GetTicks();
        m_toasts.erase(std::remove_if(m_toasts.begin(), m_toasts.end(),
                                      [&](const Toast& t) { return now - t.time > (t.error ? 7000u : 3500u); }),
                       m_toasts.end());
        float s = m_ui_scale;
        ImGuiViewport* vp = ImGui::GetMainViewport();
        float y = vp->Size.y - 16 * s;
        for (int i = (int)m_toasts.size() - 1; i >= 0; i--) {
                const Toast& t = m_toasts[i];
                char name[32];
                SDL_snprintf(name, sizeof(name), "##toast%d", i);
                ImGui::SetNextWindowPos(ImVec2(vp->Size.x - 16 * s, y), ImGuiCond_Always, ImVec2(1, 1));
                ImGui::SetNextWindowBgAlpha(0.96f);
                ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(12 * s, 9 * s));
                ImGui::PushStyleVar(ImGuiStyleVar_WindowBorderSize, 1.0f);
                ImGui::PushStyleColor(ImGuiCol_Border, theme::im4(t.error ? theme::error : theme::border_strong));
                ImGui::Begin(name, nullptr, ImGuiWindowFlags_NoDecoration | ImGuiWindowFlags_AlwaysAutoResize |
                                                    ImGuiWindowFlags_NoSavedSettings | ImGuiWindowFlags_NoFocusOnAppearing |
                                                    ImGuiWindowFlags_NoNav | ImGuiWindowFlags_NoInputs);
                ImGui::PushTextWrapPos(420 * s);
                ImGui::TextUnformatted(t.text.c_str());
                ImGui::PopTextWrapPos();
                y -= ImGui::GetWindowHeight() + 8 * s;
                ImGui::End();
                ImGui::PopStyleColor();
                ImGui::PopStyleVar(2);
        }
}

/* ------------------------------------------------------------------------
 * Shortcuts that work everywhere
 */
void App::shortcuts()
{
        ImGuiIO& io = ImGui::GetIO();
        if (!io.KeyCtrl) return;
        Document* d = active_doc();
        if (ImGui::IsKeyPressed(ImGuiKey_S, false)) {
                m_canvas.stop_interaction();
                save_all();
                if (d && !d->dirty) notify("Saved " + d->title());
        }
        if (io.WantTextInput) return;
        if (ImGui::IsKeyPressed(ImGuiKey_N, false)) new_canvas("");
        if (ImGui::IsKeyPressed(ImGuiKey_O, false)) open_folder_dialog();
        if (ImGui::IsKeyPressed(ImGuiKey_B, false)) m_sidebar = !m_sidebar;
        if (ImGui::IsKeyPressed(ImGuiKey_W, false) && m_active >= 0) close_tab(m_active);
        int n = (int)m_docs.size();
        if (n > 1) {
                bool next = ImGui::IsKeyPressed(ImGuiKey_PageDown) || (ImGui::IsKeyPressed(ImGuiKey_Tab) && !io.KeyShift);
                bool prev = ImGui::IsKeyPressed(ImGuiKey_PageUp) || (ImGui::IsKeyPressed(ImGuiKey_Tab) && io.KeyShift);
                if (next) activate_tab((m_active + 1) % n);
                if (prev) activate_tab((m_active + n - 1) % n);
        }
}

/* ------------------------------------------------------------------------
 * Frame
 */
void App::ui()
{
        ImGuiViewport* vp = ImGui::GetMainViewport();
        float W = vp->Size.x, H = vp->Size.y;
        float s = m_ui_scale;
        float ribbon_w = 44 * s;
        float sidebar_w = m_sidebar ? std::min(m_sidebar_w * s, W * 0.6f) : 0.0f;
        float tab_h = 40 * s;
        float main_x = ribbon_w + sidebar_w;

        ribbon_ui(0, ribbon_w, H);
        if (m_sidebar) sidebar_ui(ribbon_w, sidebar_w, H);
        else m_sidebar_focused = false;
        tabs_ui(main_x, W - main_x);

        ImVec2 origin(main_x, tab_h), size(W - main_x, H - tab_h);
        float ppp = m_win.window_logical_size.w > 0 && m_win.ptr_window_texture
                            ? (float)m_win.ptr_window_texture->w / (float)m_win.window_logical_size.w
                            : 2.0f;
        Document* d = active_doc();
        bool keys = !m_sidebar_focused && m_rename_path.empty();
        m_canvas.ui(d, origin, size, s, ppp, keys);
        if (!d) empty_state_ui(origin, size);

        dialogs_ui();
        toasts_ui();
        shortcuts();
}

void App::process_event(const SDL_Event& ev)
{
        ImGui_ImplSDL3_ProcessEvent(&ev);
        switch (ev.type) {
        case SDL_EVENT_QUIT:
        case SDL_EVENT_TERMINATING:
                m_running = false;
                break;
        case SDL_EVENT_WINDOW_CLOSE_REQUESTED:
                if (ev.window.windowID == SDL_GetWindowID(m_win.ptr_window)) m_running = false;
                break;
        case SDL_EVENT_WINDOW_DISPLAY_SCALE_CHANGED:
        case SDL_EVENT_DISPLAY_CONTENT_SCALE_CHANGED:
                apply_scale();
                break;
        case SDL_EVENT_WINDOW_FOCUS_GAINED:
                rescan();
                check_external_changes();
                break;
        case SDL_EVENT_WILL_ENTER_BACKGROUND:
        case SDL_EVENT_WINDOW_FOCUS_LOST:
                // Save right away when the user switches to another program
                if (!m_canvas.is_busy()) save_all();
                break;
        case SDL_EVENT_DROP_FILE: {
                if (!ev.drop.data) break;
                std::string path = fs::normalize(ev.drop.data);
                if (fs::is_directory(path)) set_root(path);
                else if (fs::extension(path) == CANVAS_EXT) open_canvas(path);
                else if (Document* d = active_doc()) m_canvas.drop_file(d, path, ImVec2(ev.drop.x, ev.drop.y));
                break;
        }
        default:
                break;
        }
}

void App::frame()
{
        // The window texture follows the window size (cheap if nothing changed)
        if (HandlWindowResizing(&m_win) != 0) SDL_Log("Failed to handle the window size: %s", SDL_GetError());
        if (m_win.window_pixel_size.w < 1 || m_win.window_pixel_size.h < 1) return;   // minimised

        if (!BeginWindowFrame(&m_win)) return;
        ui();
        if (Document* d = active_doc()) m_canvas.render(d);
        if (!EndWindowFrame(&m_win)) SDL_Log("Failed to render the window: %s", SDL_GetError());
}

void App::run()
{
        Uint64 last_check = SDL_GetTicks();
        while (m_running) {
                // Wait for events while nothing happens, to keep the CPU idle
                SDL_Event ev;
                bool busy = m_active_frames > 0 || m_canvas.is_busy() || !m_toasts.empty() ||
                            ImGui::IsMouseDown(ImGuiMouseButton_Left) || ImGui::IsMouseDown(ImGuiMouseButton_Right);
                bool got = busy ? SDL_PollEvent(&ev) : SDL_WaitEventTimeout(&ev, 500);
                if (got) {
                        process_event(ev);
                        while (SDL_PollEvent(&ev)) process_event(ev);
                        m_active_frames = 12;   // a few frames for hover effects and tooltips
                } else if (m_active_frames > 0) {
                        m_active_frames--;
                }

                // Folder chosen in the dialog
                {
                        std::lock_guard<std::mutex> lock(m_dialog_mutex);
                        if (m_dialog_done) {
                                m_dialog_done = false;
                                if (!m_dialog_result.empty()) {
                                        save_all();
                                        set_root(m_dialog_result);
                                        m_expanded.clear();
                                }
                                m_active_frames = 12;
                        }
                }

                frame();
                autosave();

                Uint64 now = SDL_GetTicks();
                if (now - last_check > 2000) {
                        last_check = now;
                        if (now - m_last_scan > 2000) rescan();
                        check_external_changes();
                }
        }
}
