// Exercises patch_notice.cpp's update check without the engine: version parsing, the cache file,
// the show/hide answers for a fake component, and the GitHub request (offline or online).
// Build (from the project folder): i686-w64-mingw32-g++ -std=c++17 -O1 -static -Isrc -o update_check.exe test/update_check.cpp ; run with wine
// The version checks assume TWS2FIX_VERSION 0.9.2; update them with the version.
#include "../src/patch_notice.cpp"
#include <cstdarg>
Config g_cfg; EngineInfo g_engine;
void Log(const char* fmt, ...) { va_list a; va_start(a, fmt); vprintf(fmt, a); va_end(a); printf("\n"); fflush(stdout); }
void* InstallDetour(void*, void*, size_t) { return nullptr; }
static bool Orig(const EngineStringA*) { return false; }
struct FakeComp { uint8_t pad[0x88]; EngineStringA name; uint8_t pad2[0xF5 - 0x88 - sizeof(EngineStringA)]; uint8_t visible; };
static_assert(offsetof(FakeComp, visible) == 0xF5, "layout");
int main(int argc, char** argv) {
    (void)argc; (void)argv;
    {   // write the results next to the exe, so a double-click run leaves them in update_check_out.txt
        wchar_t p[MAX_PATH]; GetModuleFileNameW(nullptr, p, MAX_PATH);
        std::wstring o = p; o = o.substr(0, o.find_last_of(L"\\/")) + L"\\update_check_out.txt";
        _wfreopen(o.c_str(), L"w", stdout);
    }
    int bad = 0;
    auto check = [&](bool ok, const char* what) { printf("%s %s\n", ok ? "ok  " : "FAIL", what); if (!ok) bad++; };
    check(IsNewer("v0.9.3"), "v0.9.3 newer than 0.9.2");
    check(IsNewer("v0.10.0"), "v0.10.0 newer");
    check(IsNewer("v1.0"), "v1.0 newer");
    check(!IsNewer("v0.9.2"), "v0.9.2 (this build) not newer");
    check(!IsNewer("v0.8.9"), "v0.8.9 not newer");
    check(!IsNewer("garbage"), "garbage not newer");
    char t[32];
    check(!CleanTag("v0.9.1\"<x>", 10, t), "bad chars refused");
    check(CleanTag("v0.9.1", 6, t) && !strcmp(t, "v0.9.1"), "clean tag");
    o_IsHidden = Orig;
    FakeComp c = {}; const char* nm = "tws2fix_show_update_notice";
    c.name = { (uint32_t)strlen(nm), 32, nm };
    check(my_IsHidden(&c.name) && c.visible == 0, "update box hidden with no newer release");
    FakeComp h = {}; const char* hn = "tws2fix_hide_notice"; h.name = { (uint32_t)strlen(hn), 32, hn };
    check(my_IsHidden(&h.name), "install notice hidden");
    FakeComp o = {}; const char* on = "sp_tx"; o.name = { 5, 16, on };
    check(!my_IsHidden(&o.name), "other names left to the game");
    // cache with an older tag, then a newer one
    std::wstring cp = CachePath();
    WriteCache(cp, "v0.8.9"); ReadCache(cp);
    check(!g_updateAvailable, "older cached tag: no notice");
    WriteCache(cp, "v0.9.5"); ReadCache(cp);
    check(g_updateAvailable && my_IsHidden(&c.name) == false && c.visible == 1, "newer cached tag: update box shown");
    DeleteFileW(cp.c_str());
    // the network request itself (whatever the network state): must return, never crash
    const wchar_t* hosts[] = { L"api.github.com", L"no-such-host.invalid", L"10.255.255.1" };
    for (const wchar_t* host : hosts) {
        kApiHost = host;
        printf("-- request to %ls\n", host); fflush(stdout);
        DWORD t0 = GetTickCount();
        UpdateThread(nullptr);
        printf("request finished after %lu ms\n", GetTickCount() - t0);
    }
    DeleteFileW(cp.c_str());
    printf(bad ? "%d FAILED\n" : "all passed\n", bad);
    return bad;
}
