/*
 * json.hpp - Minimal JSON value, parser and writer for OpenBoard.
 *
 * Canvas files are stored as JSON Canvas documents (https://jsoncanvas.org),
 * the plain text format that Obsidian uses for its .canvas files. This module
 * is a small self contained JSON implementation, so OpenBoard needs no
 * library besides SDL3 and SDL3_ttf.
 *
 * Objects keep the order of their keys, so a file that is loaded and saved
 * again keeps its layout, and unknown keys (for example from a newer Obsidian
 * version or a plugin) are kept as they are.
 */

#ifndef OPENBOARD_JSON_HEADER_GUARD
#define OPENBOARD_JSON_HEADER_GUARD

#include <string>
#include <utility>
#include <vector>

namespace json {

enum class Type { Null, Bool, Number, String, Array, Object };

struct Value {
        Type type = Type::Null;
        bool b = false;
        double num = 0.0;
        std::string str;
        std::vector<Value> arr;
        std::vector<std::pair<std::string, Value>> obj;

        Value() = default;
        static Value make_bool(bool v);
        static Value make_number(double v);
        static Value make_string(const std::string& v);
        static Value make_array();
        static Value make_object();

        bool is_null() const { return type == Type::Null; }
        bool is_object() const { return type == Type::Object; }
        bool is_array() const { return type == Type::Array; }
        bool is_string() const { return type == Type::String; }
        bool is_number() const { return type == Type::Number; }
        bool is_bool() const { return type == Type::Bool; }

        // Object access, find() returns NULL if the key is missing
        const Value* find(const std::string& key) const;
        Value* find(const std::string& key);
        void set(const std::string& key, const Value& v);
        void erase(const std::string& key);

        // Typed getters with defaults
        std::string get_string(const std::string& key, const std::string& def = "") const;
        double get_number(const std::string& key, double def = 0.0) const;
        bool get_bool(const std::string& key, bool def = false) const;
};

// Parses text. Returns false (and an error message) on invalid JSON.
bool parse(const std::string& text, Value& out, std::string* ptr_error = nullptr);

// Writes a value on one line without spaces.
std::string write_compact(const Value& v);

// Appends a JSON string literal (with quotes and escapes) to out.
void write_string(std::string& out, const std::string& s);

// Appends a number; integral values are written without a fraction.
void write_number(std::string& out, double d);

} // namespace json

#endif
