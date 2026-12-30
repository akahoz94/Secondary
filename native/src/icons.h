// Real icons for shortcuts: shell icons for files / folders / drives / .lnk, favicons for websites.
#pragma once
#include <windows.h>
#include <gdiplus.h>
#include <memory>
#include <string>

// Result handed from a favicon worker thread back to the UI thread.
struct IconResult { std::wstring target; std::string bytes; };

bool isWebTarget(const std::wstring& target);

// Shell icon for a file, folder, drive letter or .lnk shortcut (resolved by the shell).
std::shared_ptr<Gdiplus::Bitmap> shellIconFor(const std::wstring& path);

// Blocking download of a site's favicon bytes (call from a worker thread; no GDI+ here).
std::string fetchFaviconBytes(const std::wstring& url);

// Decode .ico / .png / .jpeg / .bmp / .gif bytes into a normalized bitmap (UI thread only).
std::shared_ptr<Gdiplus::Bitmap> decodeIconBytes(const std::string& bytes, int maxSide = 48);
