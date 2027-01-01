// Lists every place in the engine that the DLL changes, by comparing the module before and after the patches.
// Build: i686-w64-mingw32-g++ -std=c++17 -O1 -static -o battle_switch_check.exe battle_switch_check.cpp
// Run next to empire.retail.dll, dinput8.dll and tws2fix.ini: WINEDLLOVERRIDES="dinput8=n,b" wine battle_switch_check.exe
// With battle_fixes=0 the list must be the same as with no [battle] change at all.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <vector>
int main() {
    if (!LoadLibraryW(L"dinput8.dll")) { printf("dinput8.dll not loaded\n"); return 99; }
    HMODULE m = LoadLibraryExW(L"empire.retail.dll", nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("engine load failed %lu\n", GetLastError()); return 99; }
    const uint8_t* b = (const uint8_t*)m;
    const IMAGE_NT_HEADERS* nt = (const IMAGE_NT_HEADERS*)(b + ((const IMAGE_DOS_HEADER*)b)->e_lfanew);
    const size_t n = nt->OptionalHeader.SizeOfImage;
    std::vector<uint8_t> before(b, b + n);
    GetProcAddress(m, "entry_point"); Sleep(500);
    for (size_t i = 0, last = (size_t)-100; i < n; i++)
        if (b[i] != before[i]) { if (i - last > 16) printf("0x%08X\n", (unsigned)i); last = i; }
    fflush(stdout);
    return 0;
}
