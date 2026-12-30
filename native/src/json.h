// Minimal JSON DOM used for settings / shortcuts / weather payloads.
#pragma once
#include <windows.h>
#include <string>
#include <vector>
#include <map>
#include <cstdio>
#include <cmath>

struct J {
    enum Type { Null, Bool, Num, Str, Arr, Obj } t = Null;
    bool b = false; double n = 0; std::wstring s; std::vector<J> a; std::map<std::wstring, J> o;
    static J boolean(bool v) { J j; j.t = Bool; j.b = v; return j; }
    static J num(double v) { J j; j.t = Num; j.n = v; return j; }
    static J str(const std::wstring& v) { J j; j.t = Str; j.s = v; return j; }
    static J arr() { J j; j.t = Arr; return j; }
    static J obj() { J j; j.t = Obj; return j; }
    bool has(const wchar_t* k) const { return t == Obj && o.count(k) != 0; }
    const J& at(const wchar_t* k) const { static const J nil; auto it = o.find(k); return it == o.end() ? nil : it->second; }
    std::wstring ws(const wchar_t* k, const std::wstring& d = L"") const { const J& v = at(k); return v.t == Str ? v.s : d; }
    double numv(const wchar_t* k, double d = 0) const { const J& v = at(k); return v.t == Num ? v.n : d; }
    bool boolv(const wchar_t* k, bool d = false) const { const J& v = at(k); return v.t == Bool ? v.b : d; }
    bool isnull(const wchar_t* k) const { return !has(k) || at(k).t == Null; }
    J& set(const wchar_t* k, const J& v) { t = Obj; o[k] = v; return *this; }
    J& push(const J& v) { t = Arr; a.push_back(v); return *this; }
};

inline std::wstring jWiden(const std::string& u) {
    if (u.empty()) return L"";
    int n = MultiByteToWideChar(CP_UTF8, 0, u.data(), (int)u.size(), nullptr, 0);
    std::wstring w(n, 0); MultiByteToWideChar(CP_UTF8, 0, u.data(), (int)u.size(), w.data(), n); return w;
}
inline std::string jNarrow(const std::wstring& w) {
    if (w.empty()) return "";
    int n = WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), nullptr, 0, nullptr, nullptr);
    std::string u(n, 0); WideCharToMultiByte(CP_UTF8, 0, w.data(), (int)w.size(), u.data(), n, nullptr, nullptr); return u;
}
inline void jUtf8(std::string& out, unsigned cp) {
    if (cp < 0x80) out += (char)cp;
    else if (cp < 0x800) { out += (char)(0xC0 | (cp >> 6)); out += (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { out += (char)(0xE0 | (cp >> 12)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
    else { out += (char)(0xF0 | (cp >> 18)); out += (char)(0x80 | ((cp >> 12) & 63)); out += (char)(0x80 | ((cp >> 6) & 63)); out += (char)(0x80 | (cp & 63)); }
}

struct JParser {
    const std::string& s; size_t i = 0;
    explicit JParser(const std::string& src) : s(src) {}
    void ws() { while (i < s.size() && (s[i] == ' ' || s[i] == '\t' || s[i] == '\r' || s[i] == '\n')) ++i; }
    bool lit(const char* w) { size_t n = strlen(w); if (s.compare(i, n, w) == 0) { i += n; return true; } return false; }
    J value() {
        ws(); if (i >= s.size()) return J();
        char c = s[i];
        if (c == '{') {
            J j = J::obj(); ++i; ws();
            if (i < s.size() && s[i] == '}') { ++i; return j; }
            while (i < s.size()) {
                ws(); std::wstring k = string(); ws();
                if (i >= s.size() || s[i] != ':') return j; ++i;
                j.o[k] = value(); ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == '}') { ++i; }
                break;
            }
            return j;
        }
        if (c == '[') {
            J j = J::arr(); ++i; ws();
            if (i < s.size() && s[i] == ']') { ++i; return j; }
            while (i < s.size()) {
                j.a.push_back(value()); ws();
                if (i < s.size() && s[i] == ',') { ++i; continue; }
                if (i < s.size() && s[i] == ']') { ++i; }
                break;
            }
            return j;
        }
        if (c == '"') return J::str(string());
        if (lit("true")) return J::boolean(true);
        if (lit("false")) return J::boolean(false);
        if (lit("null")) return J();
        size_t st = i;
        while (i < s.size() && (isalnum((unsigned char)s[i]) || s[i] == '-' || s[i] == '+' || s[i] == '.' || s[i] == 'e' || s[i] == 'E')) ++i;
        J j = J::num(0); j.n = atof(s.substr(st, i - st).c_str()); return j;
    }
    std::wstring string() {
        std::string u; if (i >= s.size() || s[i] != '"') return L""; ++i;
        while (i < s.size() && s[i] != '"') {
            char c = s[i++];
            if (c == '\\' && i < s.size()) {
                char e = s[i++];
                switch (e) {
                case 'n': u += '\n'; break; case 't': u += '\t'; break; case 'r': u += '\r'; break; case 'b': u += '\b'; break; case 'f': u += '\f'; break;
                case 'u': {
                    auto hex = [&](int k) { unsigned v = 0; for (int q = 0; q < k && i < s.size(); ++q) { char h = s[i++]; v <<= 4; if (h >= '0' && h <= '9') v |= h - '0'; else if (h >= 'a' && h <= 'f') v |= h - 'a' + 10; else if (h >= 'A' && h <= 'F') v |= h - 'A' + 10; } return v; };
                    unsigned cp = hex(4);
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 1 < s.size() && s[i] == '\\' && s[i + 1] == 'u') { i += 2; unsigned lo = hex(4); cp = 0x10000 + ((cp - 0xD800) << 10) + (lo - 0xDC00); }
                    jUtf8(u, cp); break;
                }
                default: u += e;
                }
            } else u += c;
        }
        if (i < s.size()) ++i;
        return jWiden(u);
    }
};

inline J jsonParse(const std::string& utf8) { JParser p(utf8); return p.value(); }

inline void jEsc(std::string& out, const std::wstring& w) {
    std::string u = jNarrow(w); out += '"';
    for (unsigned char c : u) {
        switch (c) {
        case '"': out += "\\\""; break; case '\\': out += "\\\\"; break; case '\n': out += "\\n"; break; case '\r': out += "\\r"; break; case '\t': out += "\\t"; break;
        default: if (c < 0x20) { char buf[8]; sprintf(buf, "\\u%04x", c); out += buf; } else out += (char)c;
        }
    }
    out += '"';
}
inline void jNum(std::string& out, double v) {
    if (!std::isfinite(v)) { out += "0"; return; }
    if (v == (double)(long long)v && std::fabs(v) < 1e15) { char buf[32]; sprintf(buf, "%lld", (long long)v); out += buf; return; }
    char buf[40]; sprintf(buf, "%.15g", v); out += buf;
}
inline void jDump(std::string& out, const J& j) {
    switch (j.t) {
    case J::Null: out += "null"; break;
    case J::Bool: out += j.b ? "true" : "false"; break;
    case J::Num: jNum(out, j.n); break;
    case J::Str: jEsc(out, j.s); break;
    case J::Arr: {
        out += '['; bool first = true;
        for (auto& v : j.a) { if (!first) out += ','; first = false; jDump(out, v); }
        out += ']'; break;
    }
    case J::Obj: {
        out += '{'; bool first = true;
        for (auto& kv : j.o) { if (!first) out += ','; first = false; jEsc(out, kv.first); out += ':'; jDump(out, kv.second); }
        out += '}'; break;
    }
    }
}
inline std::string jsonDump(const J& j) { std::string out; jDump(out, j); return out; }
