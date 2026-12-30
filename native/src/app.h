// Shared application state and declarations.
#pragma once
#include "gfx.h"
#include "icons.h"
#include "media_bt.h"
#include "displays.h"
#include "brightness.h"
#include "model.h"
#include "sys.h"
#include <atomic>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>

enum PageId { PG_HOME = 0, PG_SHORTCUTS = 1, PG_GAME = 2, PG_SETTINGS = 3 };
constexpr int ID_SEARCH = 900;
constexpr UINT WM_ICON = WM_APP + 4;
LRESULT CALLBACK EditSubclassProc(HWND h, UINT m, WPARAM w, LPARAM l);

struct Hot { Rect r; std::wstring cmd; };

// Native widget geometry constants, matching WPF HomeWidget.Configure(..., new Size(320,300)).
constexpr float WNAT_W = 320.f, WNAT_H = 300.f, WPAD = 24.f;
constexpr float WMIN_W = 240.f, WMIN_H = 230.f;
constexpr float WMAX_W = WNAT_W * 3.f + WPAD, WMAX_H = WNAT_H * 3.f + WPAD;

enum DlgKind { DLG_NONE = 0, DLG_WEBSITE, DLG_SHORTCUT, DLG_CONFIRM, DLG_CITY, DLG_NOTE, DLG_TODO, DLG_EVENT, DLG_WEATHERKEY, DLG_CLOCKCOLOR };
struct DialogState {
    int kind = DLG_NONE;
    std::wstring title, message, accept = L"保存";
    std::wstring field[4];
    std::vector<HWND> edits;
    std::wstring error;
    int arg = -1;                 // widget index / shortcut index
    std::wstring arg2;
    Rect box;
};

struct EditColors { HBRUSH bg = nullptr; };

class App {
public:
    HWND hwnd = nullptr; HINSTANCE inst = nullptr;
    int W = 1200, H = 820;        // client size in DIPs
    float dpi = 1.0f;
    Settings st; std::vector<Shortcut> shortcuts;
    Theme th; bool dark = true;
    PageId page = PG_HOME;

    Gdiplus::Bitmap* back = nullptr; Gdiplus::Graphics* bg = nullptr;
    std::vector<Hot> hots;
    std::wstring hoverCmd, activeCmd, activeData;
    Rect activeRect; float activeX = 0, activeY = 0;
    bool mouseDown = false;

    // home interaction
    int dragWidget = -1, dragMode = 0; float dragOX = 0, dragOY = 0;
    Rect dragRect; double dragStartX = 0, dragStartY = 0, dragStartW = 1, dragStartH = 1;
    int dragEdges = 0;                 // 0 = move, bitmask 1=Left 2=Top 4=Right 8=Bottom
    float guideX = -1, guideY = -1;    // active snap guides (canvas-local coordinates)
    float dragPxX = 0, dragPxY = 0;    // pointer at drag start (canvas-local)
    Rect dragStartRect;                // widget rect at drag start (canvas-local)
    double origWX = 0.5, origWY = 0.5, origWS = 1, origHS = 1;
    bool origHasW = false, origHasH = false;
    int selectedWidget = -1;
    int dragShortcut = -1; float dragShortcutX = 0, dragShortcutY = 0;
    Rect canvas;                 // home widget canvas rect
    bool addMenuOpen = false;

    // dialogs / edits
    DialogState dlg;
    WNDPROC editOldProc = nullptr;
    HWND searchEdit = nullptr;
    bool suppressSearch = false;

    // runtime
    std::wstring search;
    SysMetrics metrics; int64_t lastSample = 0, lastVol = 0, lastTick = 0;
    VolInfo vol; bool volDragging = false;
    std::wstring status;
    int64_t statusUntil = 0;
    std::vector<float> gCpu, gGpu, gMem, gCpuTemp, gGpuTemp; int64_t lastGameSample = 0;
    // shortcut icons: target -> bitmap (nullptr = no icon available)
    std::map<std::wstring, std::shared_ptr<Gdiplus::Bitmap>> iconCache;
    std::set<std::wstring> iconPending;
    // media / bluetooth widget state
    MediaSnapshot media; int64_t mediaStamp = 0;
    std::shared_ptr<Gdiplus::Bitmap> mediaArt; uint64_t mediaArtRev = 0;
    std::shared_ptr<Gdiplus::Bitmap> bgImage; std::wstring bgImagePath;
    std::vector<BtDevice> btDevices;
    BrightnessInfo brightness; int64_t lastBright = 0;
    bool mediaStarted = false, btStarted = false, mediaWanted = false, btWanted = false;
    double memWS = 0, memPriv = 0; int64_t lastMemStat = 0;
    float scroll = 0, scrollTarget = 0, scrollMax = 0;
    int64_t startedAt = 0, lastInput = 0, lastTrim = 0;
    bool exiting = false; bool trimmed = false; bool applyingDisplay = false;
    bool fullscreen = false;
    bool pingWanted = false;
    bool trayAdded = false;
    HICON icon = nullptr;
    // weather async results
    std::atomic<bool> weatherBusy{ false };
    int weatherWidget = -1; WeatherData weatherResult;
    std::atomic<bool> geoBusy{ false };
    int geoWidget = -1; std::wstring geoName, geoRegion, geoCountry; double geoLat = 0, geoLon = 0; bool geoOk = false;

    bool init(HINSTANCE hinst);
    void shutdown();
    void applyTheme();
    void relayout();
    void applyDisplay(const DisplayInfo& d, bool save);   // fullscreen on d, like the WPF original
    void returnToWindow();                                // Esc / window mode
    void normalizeWidgetLayout();                         // one-time migration of legacy overlapping placements
    void setPage(PageId p);
    void invalidate();
    void toast(const std::wstring& msg);
    void saveSettingsNow();
    void saveShortcutsNow();

    // painting
    void paint();
    void paintFrame(P& p);
    void paintNav(P& p);
    void paintDialog(P& p);
    void paintHome(P& p, Rect area);
    void paintClock(P& p, Rect area);
    void paintShortcuts(P& p, Rect area);
    void paintGame(P& p, Rect area);
    void paintSettings(P& p, Rect area);
    void paintWidget(P& p, int idx, Rect frame, Rect content);
    void paintWidgetKind(P& p, Widget& w, Rect r);

    // hotspots
    int hot(const Rect& r, const std::wstring& cmd);
    bool hovered(const std::wstring& cmd) const { return hoverCmd == cmd; }
    bool pressed(const std::wstring& cmd) const { return mouseDown && activeCmd == cmd; }
    const Hot* hit(float x, float y) const;
    // Shared button painter: style 0 default, 1 primary (accent), 2 ghost, 3 danger
    bool button(P& p, const Rect& r, const std::wstring& label, const std::wstring& cmd, int style = 0, float fontSize = 13.f);

    // input
    void mouseMove(float x, float y);
    void mouseDownAt(float x, float y, int button);
    void mouseUpAt(float x, float y, int button);
    void mouseWheel(float delta);
    void keyDown(WPARAM vk);
    void onTick();
    void onClick(const std::wstring& cmd);
    void onCommand(int id);
    void onWeatherReady();
    void onGeoReady();
    // shortcut icons
    std::shared_ptr<Gdiplus::Bitmap> iconFor(const std::wstring& target);
    void prewarmIcons();
    void trimIconCache();
    bool drawIcon(P& p, const std::wstring& target, const Rect& box, float pad = 0);

    // widgets
    Rect homeCanvasRect(Rect area) const;
    Rect widgetRect(int idx, float& outScale);
    void widgetClick(Widget& w, int idx, const std::wstring& sub, float x, float y);
    void widgetTimer(Widget& w, int idx);

    // dialogs
    void openDialog(int kind, int arg, const std::wstring& arg2 = L"");
    void closeDialog();
    void dialogAccept();
    void dialogCancel();
    HWND addEdit(const std::wstring& text, Rect r, bool multiline, int id);
    std::wstring editText(HWND h);
    void layoutDialogEdits();

    // actions
    void runShortcut(int idx);
    void addWebsite(const std::wstring& name, const std::wstring& url, const std::wstring& group);
    void addShortcutEntry(const std::wstring& name, const std::wstring& target, const std::wstring& args, const std::wstring& group);
    void addWidgetByKind(const std::wstring& kind);
    void removeWidget(int idx);
    void openWidgetMenu(int idx, float sx, float sy);
    void openAddWidgetMenu(float sx, float sy);
    void openShortcutMenu(int idx, float sx, float sy);
    void openTrayMenu(float sx, float sy);
    void openHomeCustomMenu(float sx, float sy);
    void openBackgroundPicker();
    void exportShortcuts();
    void importShortcuts();
    void requestWeather(int idx);
    void requestGeocode(int idx, const std::wstring& city);
    void showSearchBox(bool show);
    void updateWindowSize();
};

extern App app;
