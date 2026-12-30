// System media session (SMTC) and Bluetooth LE battery workers. WinRT is isolated in media_bt.cpp.
#pragma once
#include <windows.h>
#include <cstdint>
#include <string>
#include <vector>

constexpr UINT WM_MEDIA = WM_APP + 5;
constexpr UINT WM_BT = WM_APP + 6;

struct MediaSnapshot {
    bool has = false, playing = false, err = false;
    bool canPrev = false, canNext = false, canToggle = false;
    std::wstring title, artist;
    int64_t posMs = 0, durMs = 0;
    std::string artwork;           // raw album cover bytes (empty when none)
    uint64_t artworkRev = 0;       // bumped whenever the cover changes
};
struct BtDevice { std::wstring name; int pct = 0; };

void mediaStart(HWND hwnd);
void mediaSetActive(bool active);
void mediaCommand(int cmd);              // 1 toggle, 2 next, 3 previous
MediaSnapshot mediaRead();

void btStart(HWND hwnd);
void btSetActive(bool active);
std::vector<BtDevice> btRead();

void mediaBtStop();
