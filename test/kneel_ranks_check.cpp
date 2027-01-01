// Runs the real engine's kneel fire code on made-up units: how many ranks the task takes, which men it
// collects, and who kneels.
// Build: i686-w64-mingw32-g++ -std=c++17 -O1 -masm=intel -static -o kneel_ranks_check.exe kneel_ranks_check.cpp
// Run next to empire.retail.dll: "wine kneel_ranks_check.exe 2" (vanilla) or, with dinput8.dll + tws2fix.ini
// beside it, WINEDLLOVERRIDES="dinput8=n,b" wine kneel_ranks_check.exe N fix (N = the ranks that should fire
// with that INI: 3 with kneel_fire_three_ranks=1, else 2). Exit code = failures.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstdlib>
#include <cstring>

static uint8_t* g_eng;
static uint32_t g_width;      // men per rank of the made-up formation

// The end of the kneel fire constructor (from its "push ranks" on), entered with the frame it expects:
// [saved esi] [return] [three arguments], esi = task. Its "ret 0xC" comes back to label 1.
extern "C" void* RunCtorTail(void* at, void* task);
asm(R"(
.globl _RunCtorTail
_RunCtorTail:
    push ebp; mov ebp, esp; push esi; push edi; push ebx
    mov eax, [ebp+8]; mov ecx, [ebp+12]
    push 0; push 0; push 0
    push offset 1f
    push esi
    mov esi, ecx
    jmp eax
1:  lea esp, [ebp-12]
    pop ebx; pop edi; pop esi; pop ebp
    ret
)");

typedef int (__thiscall *KneelFn)(void* task, void* man);
typedef void (__thiscall *CollectFn)(void* task, void* list);
static uint32_t __thiscall MenPerRank(void*, float, uint32_t) { return g_width; }

static void Put(uint8_t* p, size_t off, const void* v) { memcpy(p + off, &v, 4); }
static void Put(uint8_t* p, size_t off, uint32_t v) { memcpy(p + off, &v, 4); }

int main(int argc, char** argv) {
    const uint32_t want = argc > 1 ? atoi(argv[1]) : 2;
    const bool fix = argc > 2 && !strcmp(argv[2], "fix");
    if (fix && !LoadLibraryW(L"dinput8.dll")) { printf("dinput8.dll not loaded\n"); return 99; }
    HMODULE m = LoadLibraryExW(L"empire.retail.dll", nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("engine load failed %lu\n", GetLastError()); return 99; }
    g_eng = (uint8_t*)m;
    if (fix) { GetProcAddress(m, "entry_point"); Sleep(300); }
    printf("engine at %p, %s, %u ranks expected\n", m, fix ? "with TWS2-Fixing-Project" : "vanilla", want);
    int bad = 0;

    static uint8_t task[0x60], unit[0x700], record[0x1000], form[0x40];
    static uint8_t men[240][0x700]; static void* manPtr[240]; static uint32_t ranks[240];
    static void* vt[16]; vt[4] = (void*)MenPerRank;
    void* formObj[1] = { vt };
    for (int i = 0; i < 240; i++) { manPtr[i] = men[i]; Put(men[i], 0x218, (uint32_t)i); }
    Put(unit, 0x1C, manPtr); Put(unit, 0x510, record); Put(unit, 0x624, formObj); Put(record, 0x440, form);

    // 1. the constructor
    memset(task, 0xCC, sizeof(task));
    void* back = RunCtorTail(g_eng + 0x128474, task);
    uint32_t n; memcpy(&n, task + 0x20, 4);
    uint32_t v; memcpy(&v, task, 4);
    bool ok = back == task && n == want && v == (uint32_t)(uintptr_t)(g_eng + 0x15BABBC);
    printf("constructor: ranks = %u %s\n", n, ok ? "ok" : "WRONG"); bad += !ok;

    // 2. the men it collects and their pose, for several unit shapes
    Put(task, 4, unit); Put(task, 0x58, ranks);
    struct Case { uint32_t count, width; bool all; } cases[] = {
        { 120, 40, false }, { 160, 40, false }, { 120, 60, false }, { 100, 40, false }, { 50, 60, false },
        { 1, 40, false }, { 0, 40, false }, { 240, 10, false }, { 160, 40, true } };
    for (const Case& c : cases) {
        g_width = c.width; Put(unit, 0x18, c.count); record[0x260] = c.all; Put(task, 0x1C, 0u);
        static void* found[256]; uint32_t list[5] = { 0, 0, 256, 0, (uint32_t)(uintptr_t)found };
        ((CollectFn)(g_eng + 0x155D50))(task, list);
        uint32_t expect = c.all ? c.count : (c.width * want < c.count ? c.width * want : c.count);
        bool right = list[3] == expect; uint32_t kneel = 0, kneelWant = 0;
        for (uint32_t i = 0; i < c.count; i++) ranks[i] = i / c.width;
        for (uint32_t i = 0; i < list[3] && i < 256; i++) {
            right = right && found[i] == manPtr[i];
            int k = ((KneelFn)(g_eng + 0x1AFDA0))(task, found[i]) & 0xFF;
            kneel += k; kneelWant += i < c.width; right = right && k == (i < c.width);
        }
        printf("%3u men, %2u wide%s: %3u fire (want %3u), %2u kneel (want %2u) %s\n", c.count, c.width,
               c.all ? ", all ranks fire" : "", list[3], expect, kneel, kneelWant, right ? "ok" : "WRONG");
        bad += !right;
    }
    printf("%d failures\n", bad);
    return bad;
}
