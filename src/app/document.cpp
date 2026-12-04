/*
 * document.cpp - One open canvas: its file, contents, view, selection and
 * undo history.
 */

#include "document.hpp"

#include <algorithm>

#include "fs.hpp"

static const size_t UNDO_LIMIT = 300;

bool Document::load()
{
        std::string text;
        if (!fs::read_file(path, text)) {
                error = std::string("Could not read the file: ") + SDL_GetError();
                return false;
        }
        Canvas c;
        std::string err;
        if (!canvas_from_json(text, c, &err)) {
                error = "The file is not a valid canvas (" + err + ")";
                return false;
        }
        canvas = std::move(c);
        saved_mtime = fs::modified_time(path);
        dirty = false;
        error.clear();
        prune_selection();
        return true;
}

bool Document::save()
{
        std::string text = canvas_to_json(canvas);
        if (!fs::write_file(path, text)) {
                error = std::string("Could not save: ") + SDL_GetError();
                SDL_Log("ERROR: Saving \"%s\" failed: %s", path.c_str(), SDL_GetError());
                return false;
        }
        saved_mtime = fs::modified_time(path);
        dirty = false;
        error.clear();
        return true;
}

void Document::reload_if_changed_on_disk()
{
        if (dirty) return;   // our own changes win, they are saved soon
        SDL_Time t = fs::modified_time(path);
        if (t == 0 || t == saved_mtime) return;
        Canvas before = canvas;
        if (load()) {
                // keep the undo history usable: the old state can be restored
                m_undo.push_back(canvas_to_json(before));
                m_redo.clear();
        } else {
                saved_mtime = t;   // do not try again until it changes once more
        }
}

std::string Document::title() const
{
        return fs::stem(path);
}

void Document::checkpoint()
{
        m_undo.push_back(canvas_to_json(canvas));
        if (m_undo.size() > UNDO_LIMIT) m_undo.erase(m_undo.begin());
        m_redo.clear();
}

void Document::push_undo(const std::string& state)
{
        m_undo.push_back(state);
        if (m_undo.size() > UNDO_LIMIT) m_undo.erase(m_undo.begin());
        m_redo.clear();
}

void Document::drop_checkpoint()
{
        if (!m_undo.empty()) m_undo.pop_back();
}

void Document::mark_changed()
{
        dirty = true;
        changed_at = SDL_GetTicks();
}

void Document::restore(const std::string& state)
{
        Canvas c;
        if (canvas_from_json(state, c)) canvas = std::move(c);
        prune_selection();
        mark_changed();
}

bool Document::undo()
{
        if (m_undo.empty()) return false;
        m_redo.push_back(canvas_to_json(canvas));
        std::string state = std::move(m_undo.back());
        m_undo.pop_back();
        restore(state);
        return true;
}

bool Document::redo()
{
        if (m_redo.empty()) return false;
        m_undo.push_back(canvas_to_json(canvas));
        std::string state = std::move(m_redo.back());
        m_redo.pop_back();
        restore(state);
        return true;
}

bool Document::is_selected(const std::string& id) const
{
        return std::find(selection.begin(), selection.end(), id) != selection.end();
}

void Document::select_only(const std::string& id)
{
        selection.clear();
        selection.push_back(id);
        selected_edge.clear();
}

void Document::toggle_selected(const std::string& id)
{
        auto it = std::find(selection.begin(), selection.end(), id);
        if (it != selection.end()) selection.erase(it);
        else selection.push_back(id);
        selected_edge.clear();
}

void Document::add_selected(const std::string& id)
{
        if (!is_selected(id)) selection.push_back(id);
}

void Document::clear_selection()
{
        selection.clear();
        selected_edge.clear();
}

void Document::prune_selection()
{
        selection.erase(std::remove_if(selection.begin(), selection.end(),
                                       [&](const std::string& id) { return !canvas.find_item(id); }),
                        selection.end());
        if (!selected_edge.empty() && !canvas.find_edge(selected_edge)) selected_edge.clear();
}

TextLayout& Document::layout(const std::string& key)
{
        auto& p = m_layouts[key];
        if (!p) p = std::make_unique<TextLayout>();
        return *p;
}

void Document::forget_layouts()
{
        m_layouts.clear();
}

const std::string* Document::file_text(const std::string& root, const std::string& rel_path)
{
        CachedFile& cf = m_files[rel_path];
        Uint64 now = SDL_GetTicks();
        if (cf.checked == 0 || now - cf.checked > 2000) {
                cf.checked = now;
                std::string full = fs::join(root, rel_path);
                SDL_Time t = fs::modified_time(full);
                if (t != cf.mtime || !cf.ok) {
                        cf.mtime = t;
                        cf.ok = t != 0 && fs::read_file(full, cf.text);
                        // Very large files are cut, a card only shows the beginning
                        if (cf.ok && cf.text.size() > 20000) cf.text.resize(20000);
                }
        }
        return cf.ok ? &cf.text : nullptr;
}
