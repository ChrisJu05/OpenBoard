/*
 * json.cpp - Minimal JSON value, parser and writer for OpenBoard.
 */

#include "json.hpp"

#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>

namespace json {

Value Value::make_bool(bool v) { Value r; r.type = Type::Bool; r.b = v; return r; }
Value Value::make_number(double v) { Value r; r.type = Type::Number; r.num = v; return r; }
Value Value::make_string(const std::string& v) { Value r; r.type = Type::String; r.str = v; return r; }
Value Value::make_array() { Value r; r.type = Type::Array; return r; }
Value Value::make_object() { Value r; r.type = Type::Object; return r; }

const Value* Value::find(const std::string& key) const
{
        if (type != Type::Object) return nullptr;
        for (const auto& kv : obj)
                if (kv.first == key) return &kv.second;
        return nullptr;
}

Value* Value::find(const std::string& key)
{
        if (type != Type::Object) return nullptr;
        for (auto& kv : obj)
                if (kv.first == key) return &kv.second;
        return nullptr;
}

void Value::set(const std::string& key, const Value& v)
{
        if (type != Type::Object) { *this = make_object(); }
        Value* p = find(key);
        if (p) *p = v;
        else obj.emplace_back(key, v);
}

void Value::erase(const std::string& key)
{
        for (size_t i = 0; i < obj.size(); i++) {
                if (obj[i].first == key) { obj.erase(obj.begin() + (long)i); return; }
        }
}

std::string Value::get_string(const std::string& key, const std::string& def) const
{
        const Value* p = find(key);
        return (p && p->type == Type::String) ? p->str : def;
}

double Value::get_number(const std::string& key, double def) const
{
        const Value* p = find(key);
        return (p && p->type == Type::Number) ? p->num : def;
}

bool Value::get_bool(const std::string& key, bool def) const
{
        const Value* p = find(key);
        return (p && p->type == Type::Bool) ? p->b : def;
}

/* ------------------------------------------------------------------------
 * Parser
 */
namespace {

struct Parser {
        const char* s;
        size_t n;
        size_t i = 0;
        std::string err;
        int depth = 0;

        void ws()
        {
                while (i < n && (s[i] == ' ' || s[i] == '\t' || s[i] == '\n' || s[i] == '\r')) i++;
        }

        bool fail(const char* msg)
        {
                if (err.empty()) {
                        char buf[128];
                        snprintf(buf, sizeof(buf), "%s at offset %zu", msg, i);
                        err = buf;
                }
                return false;
        }

        static void append_utf8(std::string& out, unsigned cp)
        {
                if (cp < 0x80) {
                        out += (char)cp;
                } else if (cp < 0x800) {
                        out += (char)(0xC0 | (cp >> 6));
                        out += (char)(0x80 | (cp & 0x3F));
                } else if (cp < 0x10000) {
                        out += (char)(0xE0 | (cp >> 12));
                        out += (char)(0x80 | ((cp >> 6) & 0x3F));
                        out += (char)(0x80 | (cp & 0x3F));
                } else {
                        out += (char)(0xF0 | (cp >> 18));
                        out += (char)(0x80 | ((cp >> 12) & 0x3F));
                        out += (char)(0x80 | ((cp >> 6) & 0x3F));
                        out += (char)(0x80 | (cp & 0x3F));
                }
        }

        bool hex4(unsigned& out)
        {
                if (i + 4 > n) return fail("short unicode escape");
                out = 0;
                for (int k = 0; k < 4; k++) {
                        char c = s[i++];
                        out <<= 4;
                        if (c >= '0' && c <= '9') out |= (unsigned)(c - '0');
                        else if (c >= 'a' && c <= 'f') out |= (unsigned)(c - 'a' + 10);
                        else if (c >= 'A' && c <= 'F') out |= (unsigned)(c - 'A' + 10);
                        else return fail("bad unicode escape");
                }
                return true;
        }

        bool string(std::string& out)
        {
                if (i >= n || s[i] != '"') return fail("expected string");
                i++;
                while (i < n) {
                        char c = s[i++];
                        if (c == '"') return true;
                        if (c != '\\') { out += c; continue; }
                        if (i >= n) break;
                        char e = s[i++];
                        switch (e) {
                        case '"': out += '"'; break;
                        case '\\': out += '\\'; break;
                        case '/': out += '/'; break;
                        case 'b': out += '\b'; break;
                        case 'f': out += '\f'; break;
                        case 'n': out += '\n'; break;
                        case 'r': out += '\r'; break;
                        case 't': out += '\t'; break;
                        case 'u': {
                                unsigned cp;
                                if (!hex4(cp)) return false;
                                if (cp >= 0xD800 && cp <= 0xDBFF && i + 6 <= n && s[i] == '\\' && s[i + 1] == 'u') {
                                        size_t save = i;
                                        i += 2;
                                        unsigned lo;
                                        if (!hex4(lo)) return false;
                                        if (lo >= 0xDC00 && lo <= 0xDFFF) cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00);
                                        else i = save;
                                }
                                append_utf8(out, cp);
                                break;
                        }
                        default: return fail("bad escape");
                        }
                }
                return fail("unterminated string");
        }

        bool number(Value& out)
        {
                size_t start = i;
                if (i < n && s[i] == '-') i++;
                while (i < n && ((s[i] >= '0' && s[i] <= '9') || s[i] == '.' || s[i] == 'e' || s[i] == 'E' || s[i] == '+' || s[i] == '-')) i++;
                if (i == start) return fail("expected value");
                std::string tmp(s + start, i - start);
                char* end = nullptr;
                double d = strtod(tmp.c_str(), &end);
                if (!end || *end != '\0') return fail("bad number");
                out = Value::make_number(d);
                return true;
        }

        bool literal(const char* word)
        {
                size_t len = strlen(word);
                if (i + len > n || strncmp(s + i, word, len) != 0) return fail("bad literal");
                i += len;
                return true;
        }

        bool value(Value& out)
        {
                if (++depth > 256) return fail("nesting too deep");
                ws();
                if (i >= n) return fail("unexpected end");
                char c = s[i];
                bool ok = true;
                if (c == '{') {
                        out = Value::make_object();
                        i++;
                        ws();
                        if (i < n && s[i] == '}') { i++; depth--; return true; }
                        while (ok) {
                                ws();
                                std::string key;
                                if (!string(key)) return false;
                                ws();
                                if (i >= n || s[i] != ':') return fail("expected ':'");
                                i++;
                                Value v;
                                if (!value(v)) return false;
                                out.obj.emplace_back(std::move(key), std::move(v));
                                ws();
                                if (i < n && s[i] == ',') { i++; continue; }
                                if (i < n && s[i] == '}') { i++; break; }
                                return fail("expected ',' or '}'");
                        }
                } else if (c == '[') {
                        out = Value::make_array();
                        i++;
                        ws();
                        if (i < n && s[i] == ']') { i++; depth--; return true; }
                        while (ok) {
                                Value v;
                                if (!value(v)) return false;
                                out.arr.push_back(std::move(v));
                                ws();
                                if (i < n && s[i] == ',') { i++; continue; }
                                if (i < n && s[i] == ']') { i++; break; }
                                return fail("expected ',' or ']'");
                        }
                } else if (c == '"') {
                        out = Value::make_string("");
                        if (!string(out.str)) return false;
                } else if (c == 't') {
                        if (!literal("true")) return false;
                        out = Value::make_bool(true);
                } else if (c == 'f') {
                        if (!literal("false")) return false;
                        out = Value::make_bool(false);
                } else if (c == 'n') {
                        if (!literal("null")) return false;
                        out = Value();
                } else {
                        if (!number(out)) return false;
                }
                depth--;
                return true;
        }
};

} // namespace

bool parse(const std::string& text, Value& out, std::string* ptr_error)
{
        Parser p{ text.data(), text.size(), 0, std::string(), 0 };
        // Skip a UTF-8 byte order mark
        if (p.n >= 3 && (unsigned char)p.s[0] == 0xEF && (unsigned char)p.s[1] == 0xBB && (unsigned char)p.s[2] == 0xBF)
                p.i = 3;
        Value v;
        bool ok = p.value(v);
        if (ok) {
                p.ws();
                if (p.i != p.n) ok = p.fail("trailing characters");
        }
        if (!ok) {
                if (ptr_error) *ptr_error = p.err;
                return false;
        }
        out = std::move(v);
        return true;
}

/* ------------------------------------------------------------------------
 * Writer
 */
void write_string(std::string& out, const std::string& s)
{
        out += '"';
        for (unsigned char c : s) {
                switch (c) {
                case '"': out += "\\\""; break;
                case '\\': out += "\\\\"; break;
                case '\n': out += "\\n"; break;
                case '\r': out += "\\r"; break;
                case '\t': out += "\\t"; break;
                case '\b': out += "\\b"; break;
                case '\f': out += "\\f"; break;
                default:
                        if (c < 0x20) {
                                char buf[8];
                                snprintf(buf, sizeof(buf), "\\u%04x", c);
                                out += buf;
                        } else {
                                out += (char)c;
                        }
                }
        }
        out += '"';
}

void write_number(std::string& out, double d)
{
        if (!std::isfinite(d)) { out += '0'; return; }
        char buf[64];
        if (d == std::floor(d) && std::fabs(d) < 1e15) {
                snprintf(buf, sizeof(buf), "%lld", (long long)d);
        } else {
                snprintf(buf, sizeof(buf), "%.10g", d);
                // Locale independent decimal point
                for (char* p = buf; *p; p++) if (*p == ',') *p = '.';
        }
        out += buf;
}

static void write_value(std::string& out, const Value& v)
{
        switch (v.type) {
        case Type::Null: out += "null"; break;
        case Type::Bool: out += v.b ? "true" : "false"; break;
        case Type::Number: write_number(out, v.num); break;
        case Type::String: write_string(out, v.str); break;
        case Type::Array:
                out += '[';
                for (size_t k = 0; k < v.arr.size(); k++) {
                        if (k) out += ',';
                        write_value(out, v.arr[k]);
                }
                out += ']';
                break;
        case Type::Object:
                out += '{';
                for (size_t k = 0; k < v.obj.size(); k++) {
                        if (k) out += ',';
                        write_string(out, v.obj[k].first);
                        out += ':';
                        write_value(out, v.obj[k].second);
                }
                out += '}';
                break;
        }
}

std::string write_compact(const Value& v)
{
        std::string out;
        write_value(out, v);
        return out;
}

} // namespace json
