#include "model.h"
#include <shlobj.h>
#include <cstdarg>
#include <cwctype>
#include <algorithm>

std::wstring exePath() { wchar_t b[MAX_PATH * 2]; GetModuleFileNameW(nullptr, b, MAX_PATH * 2); return b; }
std::wstring appDir() { auto p = exePath(); auto i = p.find_last_of(L'\\'); return i == std::wstring::npos ? L"." : p.substr(0, i); }
std::wstring joinPath(const std::wstring& a, const std::wstring& b) { return a.empty() ? b : a + L"\\" + b; }
std::wstring dataDir() {
    wchar_t b[MAX_PATH]; DWORD n = GetEnvironmentVariableW(L"LOCALAPPDATA", b, MAX_PATH);
    std::wstring d = n ? std::wstring(b, n) : appDir(); return joinPath(d, L"Secondary");
}
std::wstring fmt(const wchar_t* f, ...) { wchar_t b[1024]; va_list ap; va_start(ap, f); _vsnwprintf_s(b, _countof(b), _TRUNCATE, f, ap); va_end(ap); return b; }
std::wstring trim(const std::wstring& s) {
    size_t a = 0, b = s.size(); while (a < b && iswspace(s[a])) ++a; while (b > a && iswspace(s[b - 1])) --b; return s.substr(a, b - a);
}
std::wstring lower(std::wstring s) { for (auto& c : s) c = (wchar_t)towlower(c); return s; }
bool startsWith(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && s.compare(0, p.size(), p) == 0; }
bool endsWith(const std::wstring& s, const std::wstring& p) { return s.size() >= p.size() && s.compare(s.size() - p.size(), p.size(), p) == 0; }
std::vector<std::wstring> split(const std::wstring& s, wchar_t sep) {
    std::vector<std::wstring> r; size_t st = 0;
    for (size_t i = 0; i <= s.size(); ++i) if (i == s.size() || s[i] == sep) { r.push_back(s.substr(st, i - st)); st = i + 1; }
    return r;
}
std::wstring replaceAll(std::wstring s, const std::wstring& a, const std::wstring& b) {
    if (a.empty()) return s; size_t p = 0; while ((p = s.find(a, p)) != std::wstring::npos) { s.replace(p, a.size(), b); p += b.size(); }
    return s;
}
std::wstring newId() {
    GUID g; CoCreateGuid(&g); wchar_t b[40];
    swprintf(b, 40, L"%08lx%04x%04x%02x%02x%02x%02x%02x%02x%02x%02x", g.Data1, g.Data2, g.Data3, g.Data4[0], g.Data4[1], g.Data4[2], g.Data4[3], g.Data4[4], g.Data4[5], g.Data4[6], g.Data4[7]);
    return b;
}
int64_t nowMs() { return (int64_t)GetTickCount64(); }
bool readFile(const std::wstring& path, std::string& out) {
    HANDLE h = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, 0, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    LARGE_INTEGER sz; if (!GetFileSizeEx(h, &sz) || sz.QuadPart > 16 * 1024 * 1024) { CloseHandle(h); return false; }
    out.resize((size_t)sz.QuadPart); DWORD got = 0;
    bool ok = ReadFile(h, out.data(), (DWORD)out.size(), &got, nullptr) != 0; CloseHandle(h); out.resize(got); return ok;
}
bool writeFileAtomic(const std::wstring& path, const std::string& data) {
    CreateDirectoryW(dataDir().c_str(), nullptr);
    std::wstring tmp = path + L".tmp";
    HANDLE h = CreateFileW(tmp.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h == INVALID_HANDLE_VALUE) return false;
    DWORD put = 0; bool ok = WriteFile(h, data.data(), (DWORD)data.size(), &put, nullptr) && put == data.size(); FlushFileBuffers(h); CloseHandle(h);
    if (!ok) { DeleteFileW(tmp.c_str()); return false; }
    return MoveFileExW(tmp.c_str(), path.c_str(), MOVEFILE_REPLACE_EXISTING | MOVEFILE_WRITE_THROUGH) != 0;
}
void logLine(const std::wstring& msg) {
    std::wstring dir = joinPath(dataDir(), L"Logs"); CreateDirectoryW(dataDir().c_str(), nullptr); CreateDirectoryW(dir.c_str(), nullptr);
    std::string line = jNarrow(msg) + "\r\n";
    HANDLE h = CreateFileW(joinPath(dir, L"native.log").c_str(), FILE_APPEND_DATA, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (h != INVALID_HANDLE_VALUE) { DWORD put = 0; WriteFile(h, line.data(), (DWORD)line.size(), &put, nullptr); CloseHandle(h); }
}

static J widgetToJson(const Widget& w) {
    J j = J::obj();
    j.set(L"Id", J::str(w.id)); j.set(L"Kind", J::str(w.kind));
    J pl = J::obj(); pl.set(L"X", J::num(w.x)); pl.set(L"Y", J::num(w.y)); pl.set(L"Scale", J::num(w.scale));
    pl.set(L"WidthScale", w.hasW ? J::num(w.wscale) : J()); pl.set(L"HeightScale", w.hasH ? J::num(w.hscale) : J());
    j.set(L"Placement", pl);
    j.set(L"Text", J::str(w.text)); j.set(L"Minutes", J::num(w.minutes));
    if (w.kind == L"Todo") { J ta = J::arr(); for (auto& t : w.tasks) { J tj = J::obj(); tj.set(L"Text", J::str(t.text)); tj.set(L"Done", J::boolean(t.done)); ta.push(tj); } j.set(L"Tasks", ta); }
    else j.set(L"Tasks", J());
    j.set(L"Count", J::num(w.count)); j.set(L"City", J::str(w.city)); j.set(L"EventTitle", J::str(w.eventTitle)); j.set(L"EventDate", J::str(w.eventDate));
    if (w.hasLoc) { J l = J::obj(); l.set(L"Name", J::str(w.locName)); l.set(L"Country", J::str(w.locCountry)); l.set(L"Region", J::str(w.locRegion)); l.set(L"Latitude", J::num(w.lat)); l.set(L"Longitude", J::num(w.lon)); j.set(L"Location", l); }
    else j.set(L"Location", J());
    j.set(L"MediaSource", J::str(w.mediaSource)); j.set(L"ClaudeOnline", J::boolean(w.claudeOnline)); j.set(L"UsagePaused", J::boolean(w.usagePaused));
    j.set(L"UsageProviders", J::str(w.usageProviders)); j.set(L"UsageSource", J::str(w.usageSource));
    if (w.kind == L"Shortcuts" && !w.shortcutIds.empty()) { J a = J::arr(); for (auto& s : w.shortcutIds) a.push(J::str(s)); j.set(L"ShortcutIds", a); } else j.set(L"ShortcutIds", J());
    j.set(L"BreakMinutes", J::num(w.breakMinutes));
    return j;
}
static Widget widgetFromJson(const J& j) {
    Widget w; w.id = j.ws(L"Id"); w.kind = j.ws(L"Kind");
    const J& pl = j.at(L"Placement");
    w.x = pl.numv(L"X", .5); w.y = pl.numv(L"Y", .5); w.scale = pl.numv(L"Scale", 1);
    if (!pl.isnull(L"WidthScale")) { w.hasW = true; w.wscale = pl.numv(L"WidthScale", 1); }
    if (!pl.isnull(L"HeightScale")) { w.hasH = true; w.hscale = pl.numv(L"HeightScale", 1); }
    w.text = j.ws(L"Text"); w.minutes = (int)j.numv(L"Minutes", 5);
    if (!j.isnull(L"Tasks")) for (auto& t : j.at(L"Tasks").a) { Task tk; tk.text = t.ws(L"Text"); tk.done = t.boolv(L"Done"); if (!tk.text.empty()) w.tasks.push_back(tk); }
    w.count = (int)j.numv(L"Count", 0); w.city = j.ws(L"City"); w.eventTitle = j.ws(L"EventTitle"); w.eventDate = j.ws(L"EventDate");
    if (!j.isnull(L"Location")) { const J& l = j.at(L"Location"); w.hasLoc = true; w.locName = l.ws(L"Name"); w.locCountry = l.ws(L"Country"); w.locRegion = l.ws(L"Region"); w.lat = l.numv(L"Latitude"); w.lon = l.numv(L"Longitude"); }
    w.mediaSource = j.ws(L"MediaSource", L"Local"); w.claudeOnline = j.boolv(L"ClaudeOnline"); w.usagePaused = j.boolv(L"UsagePaused");
    w.usageProviders = j.ws(L"UsageProviders", L"Both"); w.usageSource = j.ws(L"UsageSource", L"Local");
    if (!j.isnull(L"ShortcutIds")) for (auto& s : j.at(L"ShortcutIds").a) if (s.t == J::Str) w.shortcutIds.push_back(s.s);
    w.breakMinutes = (int)j.numv(L"BreakMinutes", 5);
    if (w.minutes < 1) w.minutes = 1; if (w.minutes > 1440) w.minutes = 1440;
    if (w.breakMinutes < 1) w.breakMinutes = 1; if (w.breakMinutes > 60) w.breakMinutes = 60;
    if (w.x < 0) w.x = 0; if (w.x > 1) w.x = 1; if (w.y < 0) w.y = 0; if (w.y > 1) w.y = 1;
    return w;
}

Settings loadSettings() {
    Settings s; std::string txt;
    if (!readFile(joinPath(dataDir(), L"settings.json"), txt)) return s;
    J j = jsonParse(txt); if (j.t != J::Obj) return s;
    s.displayId = j.ws(L"DisplayId"); s.mode = (int)j.numv(L"Mode", 0); s.normalSection = j.ws(L"NormalSection", L"home");
    s.theme = j.ws(L"Theme", L"System"); s.hotkey = j.ws(L"Hotkey", L"Ctrl+Alt+G");
    s.gameHighSampling = j.boolv(L"GameHighSampling"); s.gameAnim = j.boolv(L"GameAnimation");
    s.navSize = j.ws(L"NavigationSize", L"Small"); s.navPos = j.ws(L"NavigationPosition", L"Bottom"); s.language = j.ws(L"Language", L"Simplified");
    s.weatherKey = j.ws(L"WeatherApiKey"); s.clockColor = j.ws(L"ClockColor", L"Auto"); s.scLayoutHorizontal = j.ws(L"GroupLayout", L"Horizontal") != L"Vertical";
    const J& h = j.at(L"Home");
    if (h.t == J::Obj) {
        auto& c = s.home;
        c.clockStyle = h.ws(L"ClockStyle", L"Digital"); c.size = h.numv(L"Size", 1); c.x = h.numv(L"X", 0); c.y = h.numv(L"Y", .0184);
        c.use24 = h.boolv(L"Use24Hours", true); c.showSeconds = h.boolv(L"ShowSeconds", true); c.showDate = h.boolv(L"ShowDate", true);
        c.background = h.ws(L"Background", L"Static"); c.mediaPath = h.ws(L"MediaPath");
        if (!h.isnull(L"ClockWidthScale")) { c.hasCW = true; c.cw = h.numv(L"ClockWidthScale", 1); }
        if (!h.isnull(L"ClockHeightScale")) { c.hasCH = true; c.ch = h.numv(L"ClockHeightScale", 1); }
        for (auto& w : h.at(L"Widgets").a) if (w.t == J::Obj) c.widgets.push_back(widgetFromJson(w));
    }
    return s;
}
bool saveSettings(const Settings& s) {
    J j = J::obj();
    j.set(L"Version", J::num(3)); j.set(L"DisplayId", s.displayId.empty() ? J() : J::str(s.displayId)); j.set(L"Mode", J::num(s.mode));
    j.set(L"NormalSection", J::str(s.normalSection)); j.set(L"Theme", J::str(s.theme)); j.set(L"Hotkey", J::str(s.hotkey));
    j.set(L"GameHighSampling", J::boolean(s.gameHighSampling)); j.set(L"GameAnimation", J::boolean(s.gameAnim));
    J h = J::obj(); auto& c = s.home;
    h.set(L"ClockStyle", J::str(c.clockStyle)); h.set(L"Size", J::num(c.size)); h.set(L"Color", J::str(s.clockColor));
    h.set(L"X", J::num(c.x)); h.set(L"Y", J::num(c.y)); h.set(L"Use24Hours", J::boolean(c.use24)); h.set(L"ShowSeconds", J::boolean(c.showSeconds));
    h.set(L"ShowDate", J::boolean(c.showDate)); h.set(L"Background", J::str(c.background)); h.set(L"MediaPath", c.mediaPath.empty() ? J() : J::str(c.mediaPath));
    J ws = J::arr(); for (auto& w : c.widgets) ws.push(widgetToJson(w)); h.set(L"Widgets", ws);
    h.set(L"ClockWidthScale", c.hasCW ? J::num(c.cw) : J()); h.set(L"ClockHeightScale", c.hasCH ? J::num(c.ch) : J());
    j.set(L"Home", h);
    j.set(L"NavigationSize", J::str(s.navSize)); j.set(L"NavigationPosition", J::str(s.navPos)); j.set(L"Language", J::str(s.language));
    j.set(L"GroupLayout", J::str(s.scLayoutHorizontal ? L"Horizontal" : L"Vertical"));
    j.set(L"WeatherApiKey", s.weatherKey.empty() ? J() : J::str(s.weatherKey));
    j.set(L"ClockColor", J::str(s.clockColor));
    return writeFileAtomic(joinPath(dataDir(), L"settings.json"), jsonDump(j));
}

std::vector<Shortcut> loadShortcutsFrom(const std::wstring& path) {
    std::vector<Shortcut> r; std::string txt;
    if (!readFile(path, txt)) return r;
    J j = jsonParse(txt); if (j.t != J::Obj) return r;
    for (auto& e : j.at(L"Entries").a) {
        if (e.t != J::Obj) continue; Shortcut s; s.id = e.ws(L"Id"); s.name = e.ws(L"Name"); s.group = e.ws(L"Group", L"日常");
        s.icon = e.ws(L"Icon", L"↗"); s.approved = e.ws(L"ApprovedFingerprint");
        if (s.group.empty()) s.group = L"日常";
        for (auto& st : e.at(L"Steps").a) {
            if (st.t != J::Obj) continue; Step p; p.kind = st.ws(L"Kind", L"Open"); p.target = st.ws(L"Target"); p.args = st.ws(L"Arguments");
            p.wd = st.ws(L"WorkingDirectory"); p.seconds = (int)st.numv(L"Seconds", 1); p.proc = st.ws(L"ProcessName"); p.title = st.ws(L"WindowTitle");
            s.steps.push_back(p);
        }
        r.push_back(s);
    }
    return r;
}
std::vector<Shortcut> loadShortcuts() { return loadShortcutsFrom(joinPath(dataDir(), L"shortcuts.json")); }
bool saveShortcutsTo(const std::wstring& path, const std::vector<Shortcut>& list) {
    J j = J::obj(); j.set(L"Version", J::num(1)); J es = J::arr();
    for (auto& s : list) {
        J e = J::obj(); e.set(L"Id", J::str(s.id)); e.set(L"Name", J::str(s.name)); e.set(L"Group", J::str(s.group)); e.set(L"Icon", J::str(s.icon));
        J st = J::arr();
        for (auto& p : s.steps) {
            J o = J::obj(); o.set(L"Kind", J::str(p.kind)); o.set(L"Target", J::str(p.target)); o.set(L"Arguments", J::str(p.args)); o.set(L"WorkingDirectory", J::str(p.wd));
            o.set(L"Seconds", J::num(p.seconds)); o.set(L"ProcessName", J::str(p.proc)); o.set(L"WindowTitle", J::str(p.title)); st.push(o);
        }
        e.set(L"Steps", st); e.set(L"ApprovedFingerprint", s.approved.empty() ? J() : J::str(s.approved)); es.push(e);
    }
    j.set(L"Entries", es); j.set(L"GroupLayout", J::str(L"Horizontal")); j.set(L"Pending", J());
    return writeFileAtomic(path, jsonDump(j));
}
bool saveShortcuts(const std::vector<Shortcut>& list) { return saveShortcutsTo(joinPath(dataDir(), L"shortcuts.json"), list); }
