// Mod notices and the update notice.
//
// 1) "Install this library" notices. A mod can put a warning on a screen ("install the TWS2 Fixing
// project: ...") by giving the component a name that starts with "tws2fix_hide". The engine asks
// FUN_10fa0f50 (cdecl, one argument: the component's name as the engine's narrow string
// { uint32 length, uint32 capacity, char* text }, returns bool in AL) whether a component must stay
// hidden: it says yes for the multiplayer chat panels (lobby_chat, chat_panel, ...). It is asked when a
// component is built from its layout (FUN_10f7ea00 and FUN_10f80fd0 read the visible flag into +0xF5,
// then clear it on a yes) and on every UIComponent::SetVisible (FUN_10f9c360). The detour answers yes
// for names starting with "tws2fix_hide" and leaves every other name to the game. Without the library
// the game never asks about those names, so the notice shows.
//
// 2) Update notice. A mod can also carry a component named "tws2fix_show_update..." whose layout leaves
// it hidden (so players without this library, or with an older one, never see it). At start-up a
// background thread asks GitHub for the project's latest release; if it is newer than this build, the
// detour sets that component's visible flag. In all three callers the name argument is the component's
// own name field at component+0x88 and the visible flag is component+0xF5 (checked in the code), so the
// component is reached from the name pointer. The last result is kept in tws2fix_update.txt so the
// notice also shows when GitHub answers after the menu is built, or when the player is offline.
// The thread only reads the network and that file and sets one flag: no network, a timeout, a missing
// winhttp.dll or an unexpected answer all end the thread with a log line and change nothing.
//
// Address and bytes are for empire.retail.dll of the May 2023 build; the entry bytes are checked first.
#include "common.h"
#include <cstring>
#include <cstdlib>
#include <winhttp.h>

namespace {

constexpr uint32_t RVA_IS_HIDDEN = 0x00FA0F50;                         // FUN_10fa0f50
const uint8_t kHead[5] = { 0x56, 0x8B, 0x74, 0x24, 0x08 };             // push esi; mov esi,[esp+8]
const char kHidePrefix[] = "tws2fix_hide";
const char kUpdatePrefix[] = "tws2fix_show_update";
constexpr int kNameOffset = 0x88;      // component+0x88: the name string passed to FUN_10fa0f50
constexpr int kVisibleOffset = 0xF5;   // component+0xF5: visible flag

const wchar_t* kApiHost = L"api.github.com";
const wchar_t kApiPath[] = L"/repos/Psychocrysma/Total-War-Shogun-2-Fixing-and-Convenience-project/releases/latest";

struct EngineStringA { uint32_t len; uint32_t cap; const char* text; };

typedef bool (__cdecl* IsHiddenFn)(const EngineStringA* name);
IsHiddenFn o_IsHidden = nullptr;
volatile LONG g_loggedHide = 0;
volatile LONG g_loggedShow = 0;
volatile LONG g_updateAvailable = 0;
char g_latestTag[32] = {};             // written once by the update thread before g_updateAvailable is set

bool Readable(const void* p, size_t n) {
    MEMORY_BASIC_INFORMATION mbi;
    if (!p || !VirtualQuery(p, &mbi, sizeof(mbi)) || mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;
    return reinterpret_cast<const uint8_t*>(p) + n <= reinterpret_cast<const uint8_t*>(mbi.BaseAddress) + mbi.RegionSize;
}

bool NameStarts(const EngineStringA* name, const char* prefix, size_t k) {
    return name && name->len >= k && name->text && name->text[0] == prefix[0] && Readable(name->text, k)
        && memcmp(name->text, prefix, k) == 0;
}

void CopyName(const EngineStringA* name, char* buf, int n) {
    for (int i = 0; i < n - 1 && i < (int)name->len && name->text[i]; i++) buf[i] = name->text[i];
}

bool __cdecl my_IsHidden(const EngineStringA* name) {
    if (g_cfg.mod_notice_hide && NameStarts(name, kHidePrefix, sizeof(kHidePrefix) - 1)) {
        if (InterlockedIncrement(&g_loggedHide) <= 5) {
            char buf[64] = {}; CopyName(name, buf, 64);
            Log("mod_notice_hide: %s hidden", buf);
        }
        return true;
    }
    if (NameStarts(name, kUpdatePrefix, sizeof(kUpdatePrefix) - 1)) {
        if (g_updateAvailable) {
            uint8_t* vis = reinterpret_cast<uint8_t*>(const_cast<EngineStringA*>(name)) - kNameOffset + kVisibleOffset;
            if (Readable(vis, 1)) {
                *vis = 1;
                if (InterlockedIncrement(&g_loggedShow) <= 5) {
                    char buf[64] = {}; CopyName(name, buf, 64);
                    Log("update_check: %s shown (GitHub has %s, this is %s)", buf, g_latestTag, TWS2FIX_VERSION);
                }
            }
            return false;
        }
        return true;                    // no newer release known: keep it hidden whatever the layout says
    }
    return o_IsHidden(name);
}

// ---- versions -----------------------------------------------------------------------------------
// "v0.9.1", "0.9.0-pathcost-..." -> {0,9,1}. False if there is no leading number.
bool ParseVersion(const char* s, int out[3]) {
    out[0] = out[1] = out[2] = 0;
    if (!s) return false;
    if (*s == 'v' || *s == 'V') s++;
    if (*s < '0' || *s > '9') return false;
    for (int i = 0; i < 3; i++) {
        long v = 0; int digits = 0;
        while (*s >= '0' && *s <= '9' && digits < 6) { v = v * 10 + (*s - '0'); s++; digits++; }
        out[i] = (int)v;
        if (*s != '.') break;
        s++;
    }
    return true;
}

bool IsNewer(const char* tag) {
    int a[3], b[3];
    if (!ParseVersion(tag, a) || !ParseVersion(TWS2FIX_VERSION, b)) return false;
    for (int i = 0; i < 3; i++) if (a[i] != b[i]) return a[i] > b[i];
    return false;
}

// tag is copied only if it looks like a version: v, digits and dots, at most 31 chars
bool CleanTag(const char* s, size_t n, char out[32]) {
    if (n == 0 || n > 31) return false;
    for (size_t i = 0; i < n; i++) {
        char c = s[i];
        if (!((c >= '0' && c <= '9') || c == '.' || c == 'v' || c == 'V' || c == '-' || (c >= 'a' && c <= 'z'))) return false;
        out[i] = c;
    }
    out[n] = 0;
    return true;
}

std::wstring CachePath() {
    HMODULE self = nullptr;
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                            reinterpret_cast<LPCWSTR>(&CachePath), &self)
        || !GetModuleFileNameW(self, path, MAX_PATH)) return L"";
    std::wstring dir = path;
    size_t slash = dir.find_last_of(L"\\/");
    dir = (slash == std::wstring::npos) ? L"." : dir.substr(0, slash);
    return dir + L"\\tws2fix_update.txt";
}

void SetLatest(const char* tag, const char* how) {
    if (IsNewer(tag)) {
        if (!g_updateAvailable) {
            lstrcpynA(g_latestTag, tag, sizeof(g_latestTag));
            MemoryBarrier();
            InterlockedExchange(&g_updateAvailable, 1);
        }
        Log("update_check: newer release %s on GitHub (%s); this is %s", tag, how, TWS2FIX_VERSION);
    } else {
        InterlockedExchange(&g_updateAvailable, 0);   // GitHub's answer replaces an older remembered one
        Log("update_check: latest release %s (%s); this build %s is up to date", tag, how, TWS2FIX_VERSION);
    }
}

void ReadCache(const std::wstring& path) {
    if (path.empty()) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_READ, FILE_SHARE_READ, nullptr, OPEN_EXISTING, 0, nullptr);
    if (f == INVALID_HANDLE_VALUE) return;
    char buf[64] = {}; DWORD got = 0;
    BOOL ok = ReadFile(f, buf, sizeof(buf) - 1, &got, nullptr);
    CloseHandle(f);
    if (!ok) return;
    size_t n = 0; while (n < got && buf[n] && buf[n] != '\r' && buf[n] != '\n' && buf[n] != ' ') n++;
    char tag[32];
    if (CleanTag(buf, n, tag)) SetLatest(tag, "remembered from an earlier check");
}

void WriteCache(const std::wstring& path, const char* tag) {
    if (path.empty()) return;
    HANDLE f = CreateFileW(path.c_str(), GENERIC_WRITE, 0, nullptr, CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
    if (f == INVALID_HANDLE_VALUE) { Log("update_check: could not write %ls (%lu)", path.c_str(), GetLastError()); return; }
    DWORD put = 0;
    WriteFile(f, tag, (DWORD)strlen(tag), &put, nullptr);
    WriteFile(f, "\r\n", 2, &put, nullptr);
    CloseHandle(f);
}

// ---- the check ----------------------------------------------------------------------------------
struct WinHttp {
    decltype(&WinHttpOpen) Open = nullptr;
    decltype(&WinHttpSetTimeouts) SetTimeouts = nullptr;
    decltype(&WinHttpConnect) Connect = nullptr;
    decltype(&WinHttpOpenRequest) OpenRequest = nullptr;
    decltype(&WinHttpSendRequest) SendRequest = nullptr;
    decltype(&WinHttpReceiveResponse) ReceiveResponse = nullptr;
    decltype(&WinHttpQueryHeaders) QueryHeaders = nullptr;
    decltype(&WinHttpReadData) ReadData = nullptr;
    decltype(&WinHttpCloseHandle) CloseHandle = nullptr;
};

template <class T> bool Get(HMODULE m, const char* name, T& f) { f = reinterpret_cast<T>(reinterpret_cast<void*>(GetProcAddress(m, name))); return f != nullptr; }

DWORD WINAPI UpdateThread(LPVOID) {
    // Leave the start-up to the game: the menu is built from the layout first, the cached result covers it.
    Sleep(2000);
    HMODULE m = LoadLibraryW(L"winhttp.dll");
    WinHttp w;
    if (!m || !Get(m, "WinHttpOpen", w.Open) || !Get(m, "WinHttpSetTimeouts", w.SetTimeouts)
        || !Get(m, "WinHttpConnect", w.Connect) || !Get(m, "WinHttpOpenRequest", w.OpenRequest)
        || !Get(m, "WinHttpSendRequest", w.SendRequest) || !Get(m, "WinHttpReceiveResponse", w.ReceiveResponse)
        || !Get(m, "WinHttpQueryHeaders", w.QueryHeaders) || !Get(m, "WinHttpReadData", w.ReadData)
        || !Get(m, "WinHttpCloseHandle", w.CloseHandle)) {
        Log("update_check: winhttp.dll not available; no check");
        return 0;
    }
    HINTERNET ses = nullptr, con = nullptr, req = nullptr;
    char* body = nullptr; DWORD size = 0;
    const DWORD kMax = 256 * 1024;
    DWORD status = 0, statusLen = sizeof(status);
    const char* fail = nullptr; DWORD err = 0;

    ses = w.Open(L"TWS2-Fixing-Project/" TWS2FIX_VERSION, WINHTTP_ACCESS_TYPE_DEFAULT_PROXY,
                 WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0);
    if (!ses) { fail = "WinHttpOpen"; err = GetLastError(); goto done; }
    w.SetTimeouts(ses, 5000, 5000, 5000, 8000);          // resolve, connect, send, receive (ms)
    con = w.Connect(ses, kApiHost, INTERNET_DEFAULT_HTTPS_PORT, 0);
    if (!con) { fail = "connect"; err = GetLastError(); goto done; }
    req = w.OpenRequest(con, L"GET", kApiPath, nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE);
    if (!req) { fail = "request"; err = GetLastError(); goto done; }
    if (!w.SendRequest(req, L"Accept: application/vnd.github+json\r\n", (DWORD)-1L, WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        fail = "no connection to GitHub"; err = GetLastError(); goto done;
    }
    if (!w.ReceiveResponse(req, nullptr)) { fail = "no answer from GitHub"; err = GetLastError(); goto done; }
    if (!w.QueryHeaders(req, WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER, WINHTTP_HEADER_NAME_BY_INDEX,
                        &status, &statusLen, WINHTTP_NO_HEADER_INDEX)) { fail = "status"; err = GetLastError(); goto done; }
    if (status != 200) { fail = "GitHub answered with an error"; err = status; goto done; }
    body = static_cast<char*>(malloc(kMax + 1));
    if (!body) { fail = "out of memory"; goto done; }
    for (;;) {
        DWORD got = 0;
        if (size >= kMax) break;
        if (!w.ReadData(req, body + size, kMax - size, &got)) { fail = "read"; err = GetLastError(); goto done; }
        if (got == 0) break;
        size += got;
    }
    body[size] = 0;
    {
        const char* k = strstr(body, "\"tag_name\"");
        const char* q = k ? strchr(k + 10, ':') : nullptr;
        q = q ? strchr(q, '"') : nullptr;
        const char* e = q ? strchr(q + 1, '"') : nullptr;
        char tag[32];
        if (!e || !CleanTag(q + 1, (size_t)(e - q - 1), tag)) { fail = "no release tag in GitHub's answer"; goto done; }
        SetLatest(tag, "checked now");
        WriteCache(CachePath(), tag);
    }
done:
    if (fail) Log("update_check: %s (%lu); nothing changed", fail, err);
    if (body) free(body);
    if (req) w.CloseHandle(req);
    if (con) w.CloseHandle(con);
    if (ses) w.CloseHandle(ses);
    return 0;
}

} // namespace

void PatchNotice_Install() {
    if (!g_cfg.mod_notice_hide && !g_cfg.update_check) { Log("mod_notice_hide: off; update_check: off"); return; }
    if (!g_engine.knownBuild && !g_cfg.allow_unknown_build) { Log("mod_notice_hide/update_check: skipped, engine build not verified"); return; }
    uint8_t* at = reinterpret_cast<uint8_t*>(g_engine.base) + RVA_IS_HIDDEN;
    if (memcmp(at, kHead, sizeof(kHead)) != 0) { Log("mod_notice_hide: bytes at RVA 0x%08X differ; patch NOT applied", RVA_IS_HIDDEN); return; }
    o_IsHidden = reinterpret_cast<IsHiddenFn>(InstallDetour(at, reinterpret_cast<void*>(my_IsHidden), sizeof(kHead)));
    Log("mod_notice_hide: %s - UI components named tws2fix_hide* (a mod's \"install this library\" notice) stay hidden",
        !o_IsHidden ? "FAILED (detour)" : g_cfg.mod_notice_hide ? "ON" : "off");
    if (!o_IsHidden) return;
    if (!g_cfg.update_check) { Log("update_check: off"); return; }
    ReadCache(CachePath());
    HANDLE t = CreateThread(nullptr, 0, UpdateThread, nullptr, 0, nullptr);
    if (t) CloseHandle(t);
    Log("update_check: %s - asks GitHub for the latest release; a mod's tws2fix_show_update* component shows if it is newer",
        t ? "ON" : "FAILED (thread)");
}
