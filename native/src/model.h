// Settings / shortcut data model, compatible with the C# app's JSON files.
#pragma once
#include "json.h"
#include <string>
#include <vector>
#include <cstdint>

struct Task { std::wstring text; bool done = false; };
struct Widget {
    std::wstring id, kind;
    double x = .5, y = .5, scale = 1, wscale = 1, hscale = 1;
    bool hasW = false, hasH = false;
    std::wstring text; int minutes = 5; std::vector<Task> tasks; int count = 0;
    std::wstring city, eventTitle, eventDate;
    bool hasLoc = false; std::wstring locName, locCountry, locRegion; double lat = 0, lon = 0;
    std::vector<std::wstring> shortcutIds; int breakMinutes = 5;
    std::wstring mediaSource = L"Local", usageProviders = L"Both", usageSource = L"Local";
    bool claudeOnline = false, usagePaused = false;
    // runtime state (never serialized)
    int64_t tStart = 0, tAccum = 0; bool running = false, pomoBreak = false; int pomoDone = 0;
    std::wstring wDesc; double wTemp = 0, wFeel = 0, wHum = 0, wWind = 0; int64_t wStamp = 0; bool wOk = false; std::wstring wErr; bool wBusy = false;
    int calY = 0, calM = 0;
    std::vector<int> hist; // network samples (download bytes/s)
    std::vector<int> histUp; // network samples (upload bytes/s)
};
struct HomeCfg {
    std::wstring clockStyle = L"Digital"; double size = 1, x = 0, y = 0.0184;
    bool use24 = true, showSeconds = true, showDate = true;
    std::wstring background = L"Static", mediaPath;
    std::vector<Widget> widgets;
    bool hasCW = false, hasCH = false; double cw = 0, ch = 0;
};
struct Settings {
    std::wstring displayId; int mode = 0; std::wstring normalSection = L"home";
    std::wstring theme = L"System", hotkey = L"Ctrl+Alt+G";
    bool gameHighSampling = false, gameAnim = false;
    HomeCfg home;
    std::wstring navSize = L"Small", navPos = L"Bottom", language = L"Simplified";
    std::wstring weatherKey;                 // optional QWeather API key
    std::wstring clockColor = L"Auto";       // Auto or #RRGGBB
    bool scLayoutHorizontal = true;          // shortcuts group layout
};
struct Step { std::wstring kind = L"Open", target, args, wd; int seconds = 1; std::wstring proc, title; };
struct Shortcut { std::wstring id, name, group = L"日常", icon = L"↗", approved; std::vector<Step> steps; };

std::wstring dataDir();
std::wstring appDir();
std::wstring exePath();
std::wstring joinPath(const std::wstring& a, const std::wstring& b);
bool readFile(const std::wstring& path, std::string& out);
bool writeFileAtomic(const std::wstring& path, const std::string& data);
std::wstring newId();
int64_t nowMs();
std::wstring fmt(const wchar_t* f, ...);
std::wstring trim(const std::wstring& s);
std::wstring lower(std::wstring s);
bool startsWith(const std::wstring& s, const std::wstring& p);
bool endsWith(const std::wstring& s, const std::wstring& p);
std::vector<std::wstring> split(const std::wstring& s, wchar_t sep);
std::wstring replaceAll(std::wstring s, const std::wstring& a, const std::wstring& b);
void logLine(const std::wstring& msg);

Settings loadSettings();
bool saveSettings(const Settings& s);
std::vector<Shortcut> loadShortcuts();
bool saveShortcuts(const std::vector<Shortcut>& list);
std::vector<Shortcut> loadShortcutsFrom(const std::wstring& path);
bool saveShortcutsTo(const std::wstring& path, const std::vector<Shortcut>& list);
