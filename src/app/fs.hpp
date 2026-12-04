/*
 * fs.hpp - File system access for OpenBoard.
 *
 * All file access of OpenBoard goes through this module, and this module
 * only uses the SDL3 file system and IO stream API (SDL_EnumerateDirectory,
 * SDL_GetPathInfo, SDL_LoadFile, SDL_IOFromFile, SDL_RenamePath, ...), so
 * the application stays platform independent.
 *
 * Paths use '/' as separator. Windows accepts '/' as well; paths that SDL
 * returns with '\' are converted.
 */

#ifndef OPENBOARD_FS_HEADER_GUARD
#define OPENBOARD_FS_HEADER_GUARD

#include <SDL3/SDL.h>

#include <string>
#include <vector>

namespace fs {

struct Entry {
        std::string name;       // file name without directory
        std::string path;       // full path
        bool is_dir = false;
        Sint64 size = 0;
        SDL_Time modified = 0;
};

// Lists a directory (no "." / ".."), folders first, then by name (case insensitive)
bool list_directory(const std::string& dir, std::vector<Entry>& out);

bool read_file(const std::string& path, std::string& out);
// Writes to "<path>.tmp" first and renames it, so a crash never leaves a half written file
bool write_file(const std::string& path, const std::string& data);

bool exists(const std::string& path);
bool is_directory(const std::string& path);
SDL_Time modified_time(const std::string& path);

bool rename(const std::string& from, const std::string& to);
bool remove_recursive(const std::string& path);
bool make_directory(const std::string& path);
bool copy_file(const std::string& from, const std::string& to);

// Path helpers
std::string normalize(const std::string& path);   // '\' -> '/', no trailing '/' (except root)
std::string join(const std::string& dir, const std::string& name);
std::string parent(const std::string& path);
std::string file_name(const std::string& path);
std::string stem(const std::string& path);        // file name without extension
std::string extension(const std::string& path);   // ".canvas" (lower case), "" if none
std::string relative_to(const std::string& path, const std::string& root);  // "" if not below root
bool is_inside(const std::string& path, const std::string& root);
bool valid_file_name(const std::string& name);

// A path in dir that does not exist yet: "<base><ext>", "<base> 1<ext>", ...
std::string unique_path(const std::string& dir, const std::string& base, const std::string& ext);

// Well known places
std::string current_directory();
std::string base_directory();     // folder of the executable
std::string pref_directory();     // per user settings folder of OpenBoard

} // namespace fs

#endif
