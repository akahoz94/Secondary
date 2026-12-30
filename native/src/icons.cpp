// Real shortcut icons: shell icons (files, folders, drives, .lnk) and website favicons.
#include "icons.h"
#include "model.h"
#include "json.h"
#include <shellapi.h>
#include <shlwapi.h>
#include <winhttp.h>
#include <algorithm>
#include <cmath>
#include <vector>

bool isWebTarget(const std::wstring& target) {
    std::wstring low = lower(target);
    return startsWith(low, L"http://") || startsWith(low, L"https://");
}

// ---------- bitmap helpers (UI thread) ----------
static std::shared_ptr<Gdiplus::Bitmap> normalizeIcon(Gdiplus::Bitmap* src, int maxSide) {
    if (!src) return nullptr;
    int w = (int)src->GetWidth(), h = (int)src->GetHeight();
    if (w <= 0 || h <= 0) return nullptr;
    int side = (std::max)(w, h), target = side > maxSide ? maxSide : side;
    int nw = (std::max)(1, (int)lroundf((float)w * target / side)), nh = (std::max)(1, (int)lroundf((float)h * target / side));
    auto out = std::make_shared<Gdiplus::Bitmap>(nw, nh, PixelFormat32bppPARGB);
    if (out->GetLastStatus() != Gdiplus::Ok) return nullptr;
    Gdiplus::Graphics g(out.get());
    g.SetInterpolationMode(Gdiplus::InterpolationModeHighQualityBicubic);
    g.SetPixelOffsetMode(Gdiplus::PixelOffsetModeHighQuality);
    g.SetSmoothingMode(Gdiplus::SmoothingModeHighQuality);
    g.Clear(Gdiplus::Color(0, 0, 0, 0));
    g.DrawImage(src, 0, 0, nw, nh);
    return out;
}

std::shared_ptr<Gdiplus::Bitmap> shellIconFor(const std::wstring& path) {
    if (path.empty()) return nullptr;
    DWORD attr = GetFileAttributesW(path.c_str());
    UINT flags = SHGFI_ICON | SHGFI_LARGEICON;
    if (attr == INVALID_FILE_ATTRIBUTES) { flags |= SHGFI_USEFILEATTRIBUTES; attr = FILE_ATTRIBUTE_NORMAL; }
    SHFILEINFOW sfi{};
    if (!SHGetFileInfoW(path.c_str(), attr, &sfi, sizeof(sfi), flags) || !sfi.hIcon) return nullptr;
    Gdiplus::Bitmap* raw = Gdiplus::Bitmap::FromHICON(sfi.hIcon);
    DestroyIcon(sfi.hIcon);
    if (!raw) return nullptr;
    auto out = normalizeIcon(raw, 48);
    delete raw;
    return out;
}

static std::shared_ptr<Gdiplus::Bitmap> decodeStream(const unsigned char* p, size_t n, int maxSide) {
    IStream* s = SHCreateMemStream(p, (UINT)n);
    if (!s) return nullptr;
    std::shared_ptr<Gdiplus::Bitmap> out;
    Gdiplus::Bitmap* raw = Gdiplus::Bitmap::FromStream(s);
    if (raw && raw->GetLastStatus() == Gdiplus::Ok) out = normalizeIcon(raw, maxSide);
    delete raw;
    s->Release();
    return out;
}

std::shared_ptr<Gdiplus::Bitmap> decodeIconBytes(const std::string& data, int maxSide) {
    if (data.size() < 8) return nullptr;
    const unsigned char* b = (const unsigned char*)data.data();
    if (b[0] == 0 && b[1] == 0 && b[2] == 1 && b[3] == 0) {
        unsigned count = (unsigned)b[4] | ((unsigned)b[5] << 8);
        int best = -1, bestScore = -1;
        for (unsigned i = 0; i < count; ++i) {
            size_t eo = 6 + (size_t)i * 16;
            if (eo + 16 > data.size()) break;
            const unsigned char* e = b + eo;
            int w = e[0] ? e[0] : 256;
            DWORD bytes = (DWORD)e[8] | ((DWORD)e[9] << 8) | ((DWORD)e[10] << 16) | ((DWORD)e[11] << 24);
            DWORD off = (DWORD)e[12] | ((DWORD)e[13] << 8) | ((DWORD)e[14] << 16) | ((DWORD)e[15] << 24);
            if (bytes == 0 || (size_t)off + bytes > data.size()) continue;
            int side = w;
            int score = side == 32 ? 100 : side == 48 ? 96 : side == 64 ? 92 : side == 40 ? 80 : side == 24 ? 70 : side == 16 ? 60 : 30;
            if (score > bestScore) { bestScore = score; best = (int)i; }
        }
        if (best < 0) return nullptr;
        const unsigned char* e = b + 6 + (size_t)best * 16;
        DWORD bytes = (DWORD)e[8] | ((DWORD)e[9] << 8) | ((DWORD)e[10] << 16) | ((DWORD)e[11] << 24);
        DWORD off = (DWORD)e[12] | ((DWORD)e[13] << 8) | ((DWORD)e[14] << 16) | ((DWORD)e[15] << 24);
        const unsigned char* img = b + off;
        if (bytes >= 8 && img[0] == 0x89 && img[1] == 'P' && img[2] == 'N' && img[3] == 'G') return decodeStream(img, bytes, maxSide);
        HICON hi = CreateIconFromResourceEx((PBYTE)img, bytes, TRUE, 0x00030000, 0, 0, LR_DEFAULTCOLOR);
        if (!hi) return nullptr;
        Gdiplus::Bitmap* raw = Gdiplus::Bitmap::FromHICON(hi);
        DestroyIcon(hi);
        if (!raw) return nullptr;
        auto out = normalizeIcon(raw, maxSide);
        delete raw;
        return out;
    }
    if ((b[0] == 0x89 && b[1] == 'P') || (b[0] == 0xFF && b[1] == 0xD8) || (b[0] == 'B' && b[1] == 'M') || (b[0] == 'G' && b[1] == 'I'))
        return decodeStream(b, data.size(), maxSide);
    return nullptr;
}

// ---------- HTTP (worker thread) ----------
struct UrlParts { std::wstring scheme, hostPort, host, path; INTERNET_PORT port = 0; bool secure = false; bool ok = false; };

static UrlParts parseUrl(const std::wstring& url) {
    UrlParts u;
    size_t p = url.find(L"://"); if (p == std::wstring::npos) return u;
    u.scheme = lower(url.substr(0, p));
    if (u.scheme != L"http" && u.scheme != L"https") return u;
    u.secure = u.scheme == L"https";
    std::wstring rest = url.substr(p + 3);
    size_t cut = rest.find_first_of(L"/?#");
    u.hostPort = cut == std::wstring::npos ? rest : rest.substr(0, cut);
    if (cut == std::wstring::npos) u.path = L"/";
    else if (rest[cut] == L'/') u.path = rest.substr(cut);
    else u.path = L"/" + rest.substr(cut);
    size_t colon = u.hostPort.rfind(L':');
    if (colon != std::wstring::npos && u.hostPort.find(L']') == std::wstring::npos) {
        u.host = u.hostPort.substr(0, colon);
        u.port = (INTERNET_PORT)_wtoi(u.hostPort.c_str() + colon + 1);
    } else {
        u.host = u.hostPort;
        u.port = u.secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
    }
    if (u.port == 0) u.port = u.secure ? INTERNET_DEFAULT_HTTPS_PORT : INTERNET_DEFAULT_HTTP_PORT;
    u.ok = !u.host.empty();
    return u;
}

// Returns true on HTTP 200 (body filled). On 3xx, location is set and false is returned.
static bool httpGetOnce(const std::wstring& url, std::string& out, size_t maxBytes, std::wstring& location) {
    out.clear(); location.clear();
    UrlParts u = parseUrl(url); if (!u.ok) return false;
    HINTERNET h = WinHttpOpen(L"Secondary/2.0", WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY, nullptr, nullptr, 0);
    if (!h) h = WinHttpOpen(L"Secondary/2.0", WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, nullptr, nullptr, 0);
    if (!h) return false;
    WinHttpSetTimeouts(h, 4000, 4000, 6000, 6000);
    bool ok = false;
    HINTERNET c = WinHttpConnect(h, u.host.c_str(), u.port, 0);
    if (c) {
        DWORD flags = u.secure ? WINHTTP_FLAG_SECURE : 0;
        HINTERNET r = WinHttpOpenRequest(c, L"GET", u.path.c_str(), nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, flags);
        if (r && WinHttpSendRequest(r, WINHTTP_NO_ADDITIONAL_HEADERS, 0, WINHTTP_NO_REQUEST_DATA, 0, 0, 0) && WinHttpReceiveResponse(r, nullptr)) {
            DWORD status = 0, sz = sizeof(status);
            WinHttpQueryHeaders(r, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, nullptr, &status, &sz, nullptr);
            if (status == 200) {
                ok = true; DWORD avail = 0;
                while (WinHttpQueryDataAvailable(r, &avail) && avail > 0 && out.size() < maxBytes) {
                    DWORD want = (DWORD)(std::min)((size_t)avail, maxBytes - out.size());
                    std::string buf(want, 0); DWORD got = 0;
                    if (!WinHttpReadData(r, buf.data(), want, &got) || !got) break;
                    out.append(buf.data(), got);
                }
            } else if (status == 301 || status == 302 || status == 303 || status == 307 || status == 308) {
                wchar_t loc[1024]; DWORD lsz = sizeof(loc);
                if (WinHttpQueryHeaders(r, WINHTTP_QUERY_LOCATION, WINHTTP_HEADER_NAME_BY_INDEX, loc, &lsz, WINHTTP_NO_HEADER_INDEX)) location = loc;
            }
        }
        if (r) WinHttpCloseHandle(r);
        WinHttpCloseHandle(c);
    }
    WinHttpCloseHandle(h);
    return ok;
}

static bool httpGet(const std::wstring& url, std::string& out, size_t maxBytes) {
    std::wstring cur = url;
    for (int hop = 0; hop < 4; ++hop) {
        std::wstring loc;
        if (httpGetOnce(cur, out, maxBytes, loc)) return true;
        if (loc.empty()) return false;
        if (startsWith(lower(loc), L"http://") || startsWith(lower(loc), L"https://")) { cur = loc; continue; }
        UrlParts u = parseUrl(cur); if (!u.ok) return false;
        std::wstring origin = u.scheme + L"://" + u.hostPort;
        cur = origin + (loc.empty() || loc[0] != L'/' ? L"/" : L"") + loc;
    }
    return false;
}

// ---------- favicon discovery ----------
static std::wstring findIconHref(const std::wstring& html) {
    std::wstring low = lower(html);
    size_t pos = 0;
    while ((pos = low.find(L"<link", pos)) != std::wstring::npos) {
        size_t end = low.find(L'>', pos);
        if (end == std::wstring::npos) break;
        std::wstring tag = low.substr(pos, end - pos);
        size_t base = pos;
        pos = end + 1;
        size_t rp = tag.find(L"rel=");
        if (rp == std::wstring::npos) continue;
        wchar_t rq = rp + 4 < tag.size() ? tag[rp + 4] : 0;
        if (rq != L'"' && rq != L'\'') continue;
        size_t rq2 = tag.find(rq, rp + 5);
        if (rq2 == std::wstring::npos) continue;
        std::wstring rel = tag.substr(rp + 5, rq2 - rp - 5);
        if (rel.find(L"icon") == std::wstring::npos) continue;
        size_t hp = tag.find(L"href=");
        if (hp == std::wstring::npos) continue;
        wchar_t hq = hp + 5 < tag.size() ? tag[hp + 5] : 0;
        if (hq != L'"' && hq != L'\'') continue;
        size_t hq2 = tag.find(hq, hp + 6);
        if (hq2 == std::wstring::npos) continue;
        std::wstring href = trim(html.substr(base + hp + 6, hq2 - hp - 6));
        href = replaceAll(replaceAll(href, L"&amp;", L"&"), L"&#47;", L"/");
        if (!href.empty()) return href;
    }
    return L"";
}

static std::wstring resolveHref(const std::wstring& origin, const std::wstring& scheme, const std::wstring& href) {
    if (href.empty()) return L"";
    if (startsWith(lower(href), L"http://") || startsWith(lower(href), L"https://")) return href;
    if (startsWith(href, L"//")) return scheme + L":" + href;
    if (href[0] == L'/') return origin + href;
    return origin + L"/" + href;
}

std::string fetchFaviconBytes(const std::wstring& url) {
    UrlParts u = parseUrl(url); if (!u.ok) return "";
    std::wstring wOrigin = u.scheme + L"://" + u.hostPort;
    std::string body;
    if (httpGet(wOrigin + L"/favicon.ico", body, 256 * 1024) && body.size() >= 8) {
        const unsigned char* b = (const unsigned char*)body.data();
        bool looksImage = (b[0] == 0 && b[1] == 0 && b[2] == 1 && b[3] == 0) || (b[0] == 0x89 && b[1] == 'P') || (b[0] == 0xFF && b[1] == 0xD8) || (b[0] == 'B' && b[1] == 'M');
        if (looksImage) return body;
    }
    if (httpGet(url, body, 160 * 1024) && !body.empty()) {
        std::wstring href = findIconHref(jWiden(body));
        if (!href.empty()) {
            std::wstring iconUrl = resolveHref(wOrigin, u.scheme, href);
            std::string data;
            if (iconUrl != wOrigin + L"/favicon.ico" && httpGet(iconUrl, data, 256 * 1024) && data.size() >= 8) return data;
        }
    }
    if (httpGet(wOrigin + L"/apple-touch-icon.png", body, 256 * 1024) && body.size() >= 8) {
        const unsigned char* b = (const unsigned char*)body.data();
        if (b[0] == 0x89 && b[1] == 'P') return body;
    }
    return "";
}
