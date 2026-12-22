#include "json.h"
#include <cstdint>
#include <cstdio>
#include <cstdlib>
#include <cstring>

const Json &Json::operator[](const char *name) const {
    static const Json nothing;
    for (auto &f : fields) if (f.first == name) return f.second;
    return nothing;
}

std::string Json::quote(const std::string &s) {
    std::string out = "\"";
    for (unsigned char c : s) {
        if (c == '"' || c == '\\') { out += '\\'; out += char(c); }
        else if (c < 0x20) { char e[8]; snprintf(e, sizeof e, "\\u%04x", c); out += e; }
        else out += char(c);
    }
    return out + '"';
}

namespace {
struct Reader {
    const char *p, *end;
    void space() { while (p < end && std::strchr(" \t\r\n", *p) && *p) p++; }
    bool take(char c) { space(); if (p < end && *p == c) { p++; return true; } return false; }
    bool word(const char *w) {
        size_t n = std::strlen(w);
        if (size_t(end - p) < n || std::strncmp(p, w, n)) return false;
        p += n;
        return true;
    }
    bool hex(uint32_t &v) {
        if (end - p < 4) return false;
        v = 0;
        for (int i = 0; i < 4; i++) {
            char c = *p++;
            int d = c >= '0' && c <= '9' ? c - '0' : c >= 'a' && c <= 'f' ? c - 'a' + 10 : c >= 'A' && c <= 'F' ? c - 'A' + 10 : -1;
            if (d < 0) return false;
            v = v * 16 + uint32_t(d);
        }
        return true;
    }
    static void put(std::string &s, uint32_t c) {
        if (c < 0x80) s += char(c);
        else if (c < 0x800) { s += char(0xC0 | c >> 6); s += char(0x80 | (c & 63)); }
        else if (c < 0x10000) { s += char(0xE0 | c >> 12); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
        else { s += char(0xF0 | c >> 18); s += char(0x80 | (c >> 12 & 63)); s += char(0x80 | (c >> 6 & 63)); s += char(0x80 | (c & 63)); }
    }
    bool string(std::string &s) {
        if (!take('"')) return false;
        while (p < end) {
            char c = *p++;
            if (c == '"') return true;
            if (c != '\\') { s += c; continue; }
            if (p == end) return false;
            switch (c = *p++) {
            case 'n': s += '\n'; break;
            case 't': s += '\t'; break;
            case 'r': s += '\r'; break;
            case 'b': s += '\b'; break;
            case 'f': s += '\f'; break;
            case 'u': {
                uint32_t v, low;
                if (!hex(v)) return false;
                if (v >= 0xD800 && v < 0xDC00) {               // the first half of a pair
                    const char *back = p;
                    if (word("\\u") && hex(low) && low >= 0xDC00 && low < 0xE000) v = 0x10000 + ((v - 0xD800) << 10) + (low - 0xDC00);
                    else { p = back; v = 0xFFFD; }
                } else if (v >= 0xDC00 && v < 0xE000) v = 0xFFFD;
                put(s, v);
                break;
            }
            default: s += c;
            }
        }
        return false;
    }
    bool value(Json &j, int depth) {
        space();
        if (p == end || depth > 32) return false;
        if (*p == '"') { j.type = Json::Type::text; return string(j.text); }
        if (take('[')) {
            j.type = Json::Type::array;
            if (take(']')) return true;
            do { j.items.emplace_back(); if (!value(j.items.back(), depth + 1)) return false; } while (take(','));
            return take(']');
        }
        if (take('{')) {
            j.type = Json::Type::object;
            if (take('}')) return true;
            do {
                j.fields.emplace_back();
                if (!string(j.fields.back().first) || !take(':') || !value(j.fields.back().second, depth + 1)) return false;
            } while (take(','));
            return take('}');
        }
        if (word("null")) return true;
        if (word("true")) { j.type = Json::Type::boolean; return j.yes = true; }
        if (word("false")) { j.type = Json::Type::boolean; return true; }
        std::string n;
        while (p < end && *p && std::strchr("+-.0123456789eE", *p)) n += *p++;
        char *stop = nullptr;
        j.type = Json::Type::number;
        j.number = std::strtod(n.c_str(), &stop);
        return !n.empty() && !*stop;
    }
};
}

bool Json::parse(const std::string &source, Json &out) {
    out = {};
    Reader r{source.data(), source.data() + source.size()};
    bool ok = r.value(out, 0);
    r.space();
    if (ok && r.p == r.end) return true;
    out = {};
    return false;
}
