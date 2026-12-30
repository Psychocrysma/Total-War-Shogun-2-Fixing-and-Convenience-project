// Calls the engine's real campaign minimap getters FUN_11121990 (centre) and FUN_11121a80 (size) on a made-up
// campaign object, vanilla and with TWS2-Fixing-Project (src/patch_minimap.cpp).
// Build: i686-w64-mingw32-g++ -std=c++17 -O1 -static -o minimap_check.exe minimap_check.cpp
// Run next to empire.retail.dll: "wine minimap_check.exe" (vanilla) or, with dinput8.dll + tws2fix.ini beside it,
// WINEDLLOVERRIDES="dinput8=n,b" wine minimap_check.exe fix [box | detect [FILE]]   (box: tws2fix.ini has
// minimap_area=x0,y0,x1,y1; detect: automatic detection). Exit code = failures.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cstdlib>
#include <initializer_list>
struct EStr { uint32_t len, cap; wchar_t* text; };
typedef void (__fastcall *StrCtor)(EStr*, void*, const char*);
// The engine is mapped without its loader steps (several of its DLLs are not here): resolve the imports
// that exist, point the rest at a stub that reports itself, and give it its implicit TLS block.
static const char* g_missName[4096]; static int g_missCount = 0;
extern "C" void __cdecl MissingReport(int i) { printf("called missing import %s\n", g_missName[i]); fflush(stdout); ExitProcess(9); }
static void* MakeStub(const char* name) {
    static uint8_t* pool = nullptr; static int used = 0;
    if (!pool) pool = (uint8_t*)VirtualAlloc(nullptr, 65536, MEM_COMMIT, PAGE_EXECUTE_READWRITE);
    int i = g_missCount++; g_missName[i] = name;
    uint8_t* p = pool + used; used += 16;
    if (!strncmp(name, "steam_api.dll!", 14)) { p[0] = 0x31; p[1] = 0xC0; p[2] = 0xC3; return p; }   // cdecl: return 0
    p[0] = 0x68; *(int*)(p + 1) = i;                         // push i
    p[5] = 0xE8; *(int*)(p + 6) = (int)((uint8_t*)MissingReport - (p + 10));   // call MissingReport
    return p;
}
bool ResolveImports(uint8_t* b) {
    auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    int missing = 0;
    for (auto* d = (IMAGE_IMPORT_DESCRIPTOR*)(b + dir.VirtualAddress); d->Name; d++) {
        HMODULE m = LoadLibraryA((char*)b + d->Name);
        if (!m) missing++;
        auto* th = (IMAGE_THUNK_DATA32*)(b + (d->OriginalFirstThunk ? d->OriginalFirstThunk : d->FirstThunk));
        auto* iat = (IMAGE_THUNK_DATA32*)(b + d->FirstThunk);
        for (; th->u1.AddressOfData; th++, iat++) {
            FARPROC f = nullptr;
            if (m) f = (th->u1.Ordinal & IMAGE_ORDINAL_FLAG32) ? GetProcAddress(m, (LPCSTR)(uintptr_t)(th->u1.Ordinal & 0xFFFF))
                                                            : GetProcAddress(m, ((IMAGE_IMPORT_BY_NAME*)(b + th->u1.AddressOfData))->Name);
            DWORD old; VirtualProtect(iat, 4, PAGE_READWRITE, &old);
            if (!f) { static char names[4096][64]; static int nn = 0; char* nm = names[nn++];
                if (th->u1.Ordinal & IMAGE_ORDINAL_FLAG32) snprintf(nm, 64, "%s#%u", (char*)b + d->Name, (unsigned)(th->u1.Ordinal & 0xFFFF));
                else snprintf(nm, 64, "%s!%s", (char*)b + d->Name, ((IMAGE_IMPORT_BY_NAME*)(b + th->u1.AddressOfData))->Name);
                f = (FARPROC)MakeStub(nm); }
            iat->u1.Function = (DWORD)(uintptr_t)f;
            VirtualProtect(iat, 4, old, &old);
        }
    }
    printf("imports resolved (%d DLLs missing, stubbed)\n", missing); fflush(stdout);
    return true;
}
bool SetupTls(uint8_t* b) {
    auto* nt = (IMAGE_NT_HEADERS*)(b + ((IMAGE_DOS_HEADER*)b)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_TLS];
    if (!dir.VirtualAddress) { printf("no TLS\n"); return true; }
    auto* t = (IMAGE_TLS_DIRECTORY32*)(b + dir.VirtualAddress);
    uint32_t size = t->EndAddressOfRawData - t->StartAddressOfRawData + t->SizeOfZeroFill;
    uint8_t* blk = (uint8_t*)calloc(1, size + 16);
    memcpy(blk, (void*)(uintptr_t)t->StartAddressOfRawData, t->EndAddressOfRawData - t->StartAddressOfRawData);
    void** teb = (void**)NtCurrentTeb();
    void** oldArr = (void**)teb[0x2C / 4];
    void** arr = (void**)calloc(64, sizeof(void*));
    int idx = 0;
    if (oldArr) { while (idx < 32 && oldArr[idx]) { arr[idx] = oldArr[idx]; idx++; } }
    arr[idx] = blk;
    teb[0x2C / 4] = arr;
    DWORD old; uint32_t* pidx = (uint32_t*)(uintptr_t)t->AddressOfIndex;
    VirtualProtect(pidx, 4, PAGE_READWRITE, &old); *pidx = idx; VirtualProtect(pidx, 4, old, &old);
    printf("TLS block %u bytes at index %d\n", size, idx);
    return true;
}
int main(int argc, char** argv) {
    bool withFix = argc > 1 && strcmp(argv[1], "fix") == 0;
    if (withFix) printf("dinput8 proxy: %p\n", LoadLibraryW(L"dinput8.dll"));
    HMODULE eng = LoadLibraryExW(L"empire.retail.dll", nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!eng) { printf("engine load failed %lu\n", GetLastError()); return 1; }
    if (!ResolveImports((uint8_t*)eng) || !SetupTls((uint8_t*)eng)) return 1;
    {   // run the engine's CRT start-up (static constructors), as the loader would have
        auto* nt = (IMAGE_NT_HEADERS*)((uint8_t*)eng + ((IMAGE_DOS_HEADER*)eng)->e_lfanew);
        typedef BOOL (WINAPI *DllEntry)(HINSTANCE, DWORD, LPVOID);
        DllEntry e = (DllEntry)((uint8_t*)eng + nt->OptionalHeader.AddressOfEntryPoint);
        printf("engine DllMain: %d\n", e((HINSTANCE)eng, DLL_PROCESS_ATTACH, nullptr)); fflush(stdout);
    }
    printf("engine at %p\n", eng);
    if (withFix) { GetProcAddress(eng, "entry_point"); Sleep(300); }
    uint8_t* b = (uint8_t*)eng;
    StrCtor mk = (StrCtor)(b + 0x000ED420);
    typedef float* (__fastcall *Getter)(void* self, void*, float* out);
    Getter centre = (Getter)(b + 0x01121990), size = (Getter)(b + 0x01121A80);
    // campaign UI object: +0x10DE flag, +0xA98 -> A; A+8 -> B (B+0xEA0 -> C, C+0x30 -> campaign key string;
    // B+0x1494 -> theatre list -> table); A+0xB0 -> D, D+0x6E8 -> theatre record (x0,y0,x1,y1 at +0)
    static uint8_t self[0x1200], A[0x200], B[0x1600], C[0x40], D[0x800], list[8], table[0x100];
    static uint8_t recs[2][0xA0]; static EStr key;
    *(void**)(self + 0xA98) = A; *(void**)(A + 8) = B; *(void**)(A + 0xB0) = D;
    *(void**)(B + 0xEA0) = C; *(void**)(C + 0x30) = &key;
    *(void**)(B + 0x1494) = list; *(void**)list = table; *(uint32_t*)(table + 0x80) = 2; *(void**)(table + 0x84) = recs;
    mk((EStr*)(recs[0] + 0x5C), nullptr, "japan"); mk((EStr*)(recs[1] + 0x5C), nullptr, "other");
    float other[4] = { 0, 0, 100, 100 }; memcpy(recs[1], other, 16);
    struct Case { const char* what; const char* camp; float box[4]; bool nullRec; };
    const Case cases[] = {
        { "Sengoku, CA's box",            "main_japan", { -305, -240, 270, 70 }, false },
        { "Sengoku, Hokkaido add-on box", "main_japan", { -305, -240, 432, 196 }, false },
        { "Sengoku, 200% map box",        "main_japan", { -575, -310, 575, 310 }, false },
        { "Sengoku, no theatre record",   "main_japan", { 0, 0, 0, 0 }, true },
        { "Sengoku, broken record",       "main_japan", { 5, 5, 5, 5 }, false },
        { "Fall of the Samurai",          "jap_boshin", { -305, -240, 432, 196 }, false },
    };
    printf("%s\n", withFix ? "with TWS2-Fixing-Project" : "vanilla engine");
    const bool byHand = argc > 2 && strcmp(argv[2], "box") == 0;    // "fix box": tws2fix.ini has minimap_area=x0,y0,x1,y1
    int bad = 0; int32_t rel; memcpy(&rel, b + 0x0114DE65, 4);
    typedef void* (__fastcall *Find)(void* list, void*, void* name);
    Find find = (Find)(b + 0x0114DE69 + rel);
    printf("click lookup: %s\n", (uint8_t*)find == b + 0x008EEF50 ? "the engine's" : "redirected to the DLL");
    for (const Case& c : cases) {
        mk(&key, nullptr, c.camp);
        memcpy(recs[0], c.box, 16);
        *(void**)(D + 0x6E8) = c.nullRec ? nullptr : recs[0];
        Sleep(300);      // the DLL keeps its answer for a quarter second
        float ce[2] = { 99, 99 }, sz[2] = { 99, 99 };
        centre(self, nullptr, ce); size(self, nullptr, sz);
        printf("  %-30s centre %7.1f,%7.1f  size %6.1f x %5.1f  -> area %7.1f,%7.1f .. %6.1f,%6.1f\n", c.what, ce[0], ce[1], sz[0], sz[1],
               ce[0] - sz[0] / 2, ce[1] - sz[1] / 2, ce[0] + sz[0] / 2, ce[1] + sz[1] / 2);
        // Clicks (TheatreMapDimensionsBL) read the record their own call at 0x1114DE64 finds.
        EStr japan, nowhere; mk(&japan, nullptr, "japan"); mk(&nowhere, nullptr, "nowhere");
        uint8_t before[0xA0]; memcpy(before, recs[0], sizeof(before));
        const float* cl = (const float*)find(list, nullptr, &japan);
        printf("  %-30s clicks %58s %7.1f,%7.1f .. %6.1f,%6.1f\n", "", "-> area", cl[0], cl[1], cl[2], cl[3]);
        if (memcmp((const uint8_t*)cl + 16, before + 16, 0x90) || memcmp(before, recs[0], 0xA0)) { bad++; printf("    FAIL: theatre record changed\n"); }
        if (find(list, nullptr, &nowhere)) { bad++; printf("    FAIL: found a theatre that does not exist\n"); }
        const float want[4] = { ce[0] - sz[0] / 2, ce[1] - sz[1] / 2, ce[0] + sz[0] / 2, ce[1] + sz[1] / 2 };
        for (int k = 0; byHand && k < 4; k++) if (cl[k] - want[k] > 0.01f || want[k] - cl[k] > 0.01f) { bad++; printf("    FAIL: clicks and markers use different areas\n"); break; }
    }
    if (argc > 2 && strcmp(argv[2], "detect") == 0) {
        // minimap_area=auto: a made-up region picture and region list, laid out as the game keeps them in memory.
        // "fix detect FILE" uses a map's own data instead (written by tools/dev/minimap_case.py).
        struct Map { uint32_t w, h, colours, regions; float theatre[4]; uint8_t* pal; uint8_t* px; struct Reg { int32_t type; float box[4]; uint8_t rgb[4]; }* reg; };
        auto run = [&](const char* what, Map& m, const char* camp, const float* wantArea, float tol) {
            uint8_t* rec = recs[0]; memcpy(rec, m.theatre, 16);
            uint8_t* pic = (uint8_t*)calloc(1, 0x24); uint8_t* world = (uint8_t*)calloc(1, 0x60); uint8_t* lst = (uint8_t*)calloc(1, 0x20);
            uint8_t** ptrs = (uint8_t**)calloc(m.regions + 1, 4);
            *(uint32_t*)(pic + 4) = m.w; *(uint32_t*)(pic + 8) = m.h; *(void**)(pic + 0x14) = m.px; *(uint32_t*)(pic + 0x1C) = m.colours; *(void**)(pic + 0x20) = m.pal;
            *(void**)(rec + 0x78) = pic; *(void**)(B + 0x1498) = world; *(void**)(world + 0x48) = lst;
            *(uint32_t*)(lst + 0x10) = m.regions; *(void**)(lst + 0x14) = ptrs;
            for (uint32_t i = 0; i < m.regions; i++) {
                uint8_t* g = (uint8_t*)calloc(1, 0x40); uint8_t* map = (uint8_t*)calloc(1, 0xB4); uint8_t* row = (uint8_t*)calloc(1, 0x40);
                *(int32_t*)(map + 0xC) = m.reg[i].type; memcpy(map + 0x10, m.reg[i].box, 16); *(void**)(map + 0x98) = rec; memcpy(row + 0x1C, m.reg[i].rgb, 3);
                *(void**)(g + 0x10) = map; *(void**)(g + 0x14) = row; ptrs[i] = g;
            }
            *(void**)(D + 0x6E8) = rec; *(void**)(b + 0x01BC8FE4) = self; mk(&key, nullptr, camp);
            float ce[2], sz[2]; Sleep(300); DWORD t0 = GetTickCount(); centre(self, nullptr, ce); DWORD t1 = GetTickCount(); size(self, nullptr, sz);
            EStr japan; mk(&japan, nullptr, "japan"); const float* cl = (const float*)find(list, nullptr, &japan);
            const float got[4] = { ce[0] - sz[0] / 2, ce[1] - sz[1] / 2, ce[0] + sz[0] / 2, ce[1] + sz[1] / 2 };
            bool ok = true, same = true;
            for (int k = 0; k < 4; k++) { float e = got[k] - wantArea[k]; if (e > tol || e < -tol) ok = false; e = got[k] - cl[k]; if (e > 0.01f || e < -0.01f) same = false; }
            if (!ok) bad++;
            printf("  %-34s icons %7.1f,%7.1f .. %6.1f,%6.1f  clicks %7.1f,%7.1f .. %6.1f,%6.1f  %s, clicks %s, %lu ms\n", what, got[0], got[1], got[2], got[3], cl[0], cl[1], cl[2], cl[3],
                   ok ? "ok" : "WRONG", same ? "match" : "differ", t1 - t0);
            return same;
        };
        if (argc > 3) {
            FILE* f = fopen(argv[3], "rb"); Map m = {}; float want[4], tol; if (!f) { printf("no %s\n", argv[3]); return 99; }
            fread(&m, 4, 8, f); fread(want, 4, 4, f); fread(&tol, 4, 1, f);
            m.pal = (uint8_t*)malloc(1024); m.px = (uint8_t*)malloc(m.w * m.h); m.reg = (Map::Reg*)malloc(m.regions * sizeof(Map::Reg));
            fread(m.pal, 4, m.colours, f); fread(m.px, 1, m.w * m.h, f); fread(m.reg, sizeof(Map::Reg), m.regions, f); fclose(f);
            run(argv[3], m, "main_japan", want, tol); run("same, as Fall of the Samurai", m, "jap_boshin", m.theatre, 0.01f);
        } else {
            // 8 x 5 regions with ragged sizes on a 1024 x 512 picture that covers AREA plus CA's margin
            auto make = [&](float x0, float y0, float x1, float y1, const float* theatre, bool topDown, int shown) {
                Map m = {}; m.w = 1024; m.h = 512; m.colours = 256; m.regions = 42; memcpy(m.theatre, theatre, 16);
                m.pal = (uint8_t*)calloc(256, 4); m.px = (uint8_t*)calloc(m.w, m.h); m.reg = (Map::Reg*)calloc(42, sizeof(Map::Reg));
                for (int i = 0; i < 256; i++) { m.pal[i * 4] = (uint8_t)i; m.pal[i * 4 + 1] = (uint8_t)(i * 7); m.pal[i * 4 + 2] = (uint8_t)(i * 13); m.pal[i * 4 + 3] = 255; }
                const double cx = (x0 + x1) / 2, cy = (y0 + y1) / 2, w = (x1 - x0) * 1.0223, h = (y1 - y0) * 1.02374, px0 = cx - w / 2, py0 = cy - h / 2;
                for (int i = 0; i < 40; i++) {
                    int c = i % 8, r = i / 8; int l = 40 + c * 118 + (i * 37) % 23, t = 30 + r * 92 + (i * 53) % 17, rr = l + 60 + (i * 29) % 41, bb = t + 45 + (i * 31) % 29;
                    if (i < shown) for (int y = t; y < bb; y++) for (int x = l; x < rr; x++) m.px[(topDown ? m.h - 1 - y : y) * m.w + x] = (uint8_t)(i + 1);
                    Map::Reg& g = m.reg[i]; g.box[0] = (float)(px0 + w * l / m.w); g.box[1] = (float)(py0 + h * t / m.h); g.box[2] = (float)(px0 + w * rr / m.w); g.box[3] = (float)(py0 + h * bb / m.h);
                    if (i % 13 == 5) g.box[0] -= 60;              // an island the picture does not show
                    memcpy(g.rgb, m.pal + (i + 1) * 4, 3);
                }
                m.reg[40].type = 1; memcpy(m.reg[40].rgb, m.pal + 4, 3); m.reg[41].rgb[0] = 9;    // a sea region, a colour not in the picture
                return m;
            };
            const float ca[4] = { -305, -240, 270, 70 }, big[4] = { -305, -240, 432, 196 }, game[4] = { -292.5f, -215, 247.5f, 55 }, wide[4] = { -288, -208, 792, 331 };
            Map m1 = make(wide[0], wide[1], wide[2], wide[3], big, false, 40); if (!run("picture differs from theatre box", m1, "main_japan", wide, 1.0f)) bad++;
            Map m2 = make(wide[0], wide[1], wide[2], wide[3], ca, true, 40);   if (!run("same, CA's box, picture top-down", m2, "main_japan", wide, 1.0f)) bad++;
            Map m3 = make(big[0], big[1], big[2], big[3], big, false, 40);     if (!run("picture matches theatre box", m3, "main_japan", big, 0.01f)) bad++;
            Map m4 = make(-294.4f, -211.7f, 245.6f, 59.2f, ca, false, 40);     run("CA's own area: nothing changes", m4, "main_japan", game, 0.01f);
            Map m5 = make(wide[0], wide[1], wide[2], wide[3], big, false, 8);  run("picture unclear: theatre box", m5, "main_japan", big, 0.01f);
            Map m6 = make(wide[0], wide[1], wide[2], wide[3], ca, false, 0);   run("picture unclear, CA's box", m6, "main_japan", game, 0.01f);
            Map m7 = make(wide[0], wide[1], wide[2], wide[3], big, false, 40); run("Fall of the Samurai: untouched", m7, "jap_boshin", big, 0.01f);
        }
    }
    printf("%d failures\n", bad);
    fflush(stdout);
    return bad;
}
