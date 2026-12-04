/*
 * fs.cpp - File system access for OpenBoard, implemented with SDL3 only.
 */

#include "fs.hpp"

#include <algorithm>
#include <cctype>

namespace fs {

std::string normalize(const std::string& path)
{
        std::string p = path;
        std::replace(p.begin(), p.end(), '\\', '/');
        // Remove trailing separators, but keep "/" and "C:/"
        while (p.size() > 1 && p.back() == '/') {
                if (p.size() == 3 && p[1] == ':') break;
                p.pop_back();
        }
        return p;
}

std::string join(const std::string& dir, const std::string& name)
{
        if (dir.empty()) return name;
        std::string d = normalize(dir);
        if (d.back() == '/') return d + name;
        return d + "/" + name;
}

std::string parent(const std::string& path)
{
        std::string p = normalize(path);
        size_t pos = p.find_last_of('/');
        if (pos == std::string::npos) return "";
        if (pos == 0) return "/";
        if (pos == 2 && p[1] == ':') return p.substr(0, 3);
        return p.substr(0, pos);
}

std::string file_name(const std::string& path)
{
        std::string p = normalize(path);
        size_t pos = p.find_last_of('/');
        return pos == std::string::npos ? p : p.substr(pos + 1);
}

std::string extension(const std::string& path)
{
        std::string name = file_name(path);
        size_t pos = name.find_last_of('.');
        if (pos == std::string::npos || pos == 0) return "";
        std::string ext = name.substr(pos);
        for (char& c : ext) c = (char)std::tolower((unsigned char)c);
        return ext;
}

std::string stem(const std::string& path)
{
        std::string name = file_name(path);
        size_t pos = name.find_last_of('.');
        if (pos == std::string::npos || pos == 0) return name;
        return name.substr(0, pos);
}

bool is_inside(const std::string& path, const std::string& root)
{
        std::string p = normalize(path), r = normalize(root);
        if (p == r) return true;
        if (r.back() != '/') r += '/';
        return p.compare(0, r.size(), r) == 0;
}

std::string relative_to(const std::string& path, const std::string& root)
{
        std::string p = normalize(path), r = normalize(root);
        if (p == r) return "";
        if (r.back() != '/') r += '/';
        if (p.compare(0, r.size(), r) != 0) return "";
        return p.substr(r.size());
}

bool valid_file_name(const std::string& name)
{
        if (name.empty() || name == "." || name == "..") return false;
        for (char c : name)
                if (c == '/' || c == '\\' || c == ':' || c == '*' || c == '?' || c == '"' || c == '<' ||
                    c == '>' || c == '|' || (unsigned char)c < 0x20)
                        return false;
        return true;
}

/* ------------------------------------------------------------------------
 * Queries
 */
bool exists(const std::string& path)
{
        return SDL_GetPathInfo(path.c_str(), nullptr);
}

bool is_directory(const std::string& path)
{
        SDL_PathInfo info;
        return SDL_GetPathInfo(path.c_str(), &info) && info.type == SDL_PATHTYPE_DIRECTORY;
}

SDL_Time modified_time(const std::string& path)
{
        SDL_PathInfo info;
        if (!SDL_GetPathInfo(path.c_str(), &info)) return 0;
        return info.modify_time;
}

struct ListContext {
        std::string dir;
        std::vector<Entry>* ptr_out;
};

static SDL_EnumerationResult SDLCALL list_callback(void* userdata, const char* dirname, const char* fname)
{
        (void)dirname;
        ListContext* ctx = (ListContext*)userdata;
        std::string name = fname;
        if (name == "." || name == "..") return SDL_ENUM_CONTINUE;

        Entry e;
        e.name = name;
        e.path = join(ctx->dir, name);
        SDL_PathInfo info;
        if (SDL_GetPathInfo(e.path.c_str(), &info)) {
                e.is_dir = info.type == SDL_PATHTYPE_DIRECTORY;
                e.size = (Sint64)info.size;
                e.modified = info.modify_time;
        }
        ctx->ptr_out->push_back(std::move(e));
        return SDL_ENUM_CONTINUE;
}

static std::string lower(const std::string& s)
{
        std::string r = s;
        for (char& c : r) c = (char)std::tolower((unsigned char)c);
        return r;
}

bool list_directory(const std::string& dir, std::vector<Entry>& out)
{
        out.clear();
        ListContext ctx{ normalize(dir), &out };
        if (!SDL_EnumerateDirectory(ctx.dir.c_str(), list_callback, &ctx)) return false;
        std::sort(out.begin(), out.end(), [](const Entry& a, const Entry& b) {
                if (a.is_dir != b.is_dir) return a.is_dir;
                std::string la = lower(a.name), lb = lower(b.name);
                if (la != lb) return la < lb;
                return a.name < b.name;
        });
        return true;
}

/* ------------------------------------------------------------------------
 * Reading and writing
 */
bool read_file(const std::string& path, std::string& out)
{
        size_t size = 0;
        void* data = SDL_LoadFile(path.c_str(), &size);
        if (!data) return false;
        out.assign((const char*)data, size);
        SDL_free(data);
        return true;
}

static bool write_raw(const std::string& path, const std::string& data)
{
        SDL_IOStream* io = SDL_IOFromFile(path.c_str(), "wb");
        if (!io) return false;
        bool ok = data.empty() || SDL_WriteIO(io, data.data(), data.size()) == data.size();
        ok = SDL_FlushIO(io) && ok;
        ok = SDL_CloseIO(io) && ok;
        return ok;
}

bool write_file(const std::string& path, const std::string& data)
{
        std::string tmp = path + ".tmp";
        if (!write_raw(tmp, data)) {
                SDL_RemovePath(tmp.c_str());
                return false;
        }
        if (SDL_RenamePath(tmp.c_str(), path.c_str())) return true;

        // Some platforms refuse to replace an existing file: write directly
        SDL_RemovePath(tmp.c_str());
        return write_raw(path, data);
}

bool copy_file(const std::string& from, const std::string& to)
{
        return SDL_CopyFile(from.c_str(), to.c_str());
}

bool rename(const std::string& from, const std::string& to)
{
        if (exists(to)) {
                SDL_SetError("\"%s\" already exists", file_name(to).c_str());
                return false;
        }
        return SDL_RenamePath(from.c_str(), to.c_str());
}

bool make_directory(const std::string& path)
{
        return SDL_CreateDirectory(path.c_str());
}

bool remove_recursive(const std::string& path)
{
        if (is_directory(path)) {
                std::vector<Entry> entries;
                if (!list_directory(path, entries)) return false;
                for (const auto& e : entries)
                        if (!remove_recursive(e.path)) return false;
        }
        return SDL_RemovePath(path.c_str());
}

std::string unique_path(const std::string& dir, const std::string& base, const std::string& ext)
{
        std::string p = join(dir, base + ext);
        for (int i = 1; exists(p) && i < 100000; i++)
                p = join(dir, base + " " + std::to_string(i) + ext);
        return p;
}

/* ------------------------------------------------------------------------
 * Well known places
 */
std::string current_directory()
{
        char* cwd = SDL_GetCurrentDirectory();
        if (!cwd) return ".";
        std::string r = normalize(cwd);
        SDL_free(cwd);
        return r;
}

std::string base_directory()
{
        const char* base = SDL_GetBasePath();   // owned by SDL
        return base ? normalize(base) : std::string(".");
}

std::string pref_directory()
{
        char* pref = SDL_GetPrefPath("OpenBoard", "OpenBoard");
        if (!pref) return "";
        std::string r = normalize(pref);
        SDL_free(pref);
        return r;
}

} // namespace fs
