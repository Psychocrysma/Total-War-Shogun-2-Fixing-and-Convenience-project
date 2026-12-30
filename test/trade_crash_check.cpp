// Runs the real engine's AI trade checks on made-up attitude tables, with and without the partner's entry.
// Build: i686-w64-mingw32-g++ -std=c++17 -O1 -masm=intel -static -o trade_crash_check.exe trade_crash_check.cpp
// Run next to empire.retail.dll: "wine trade_crash_check.exe" (vanilla: the missing entry must crash at
// 0x10288E80) or, with dinput8.dll + tws2fix.ini beside it,
// WINEDLLOVERRIDES="dinput8=n,b" wine trade_crash_check.exe fix (it must answer no). Exit code = failures.
#include <windows.h>
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <cmath>
#include <csetjmp>

static uint8_t* g_eng; static jmp_buf g_jmp;
static volatile bool g_armed; static uint32_t g_code, g_eip, g_addr;
static LONG CALLBACK OnException(EXCEPTION_POINTERS* e) {
    if (!g_armed) return EXCEPTION_CONTINUE_SEARCH;
    g_armed = false;
    g_code = e->ExceptionRecord->ExceptionCode;
    g_eip = (uint32_t)(uintptr_t)e->ExceptionRecord->ExceptionAddress - (uint32_t)(uintptr_t)g_eng + 0x10000000;
    g_addr = e->ExceptionRecord->NumberParameters >= 2 ? (uint32_t)e->ExceptionRecord->ExceptionInformation[1] : 0;
    longjmp(g_jmp, 1);
}

// Calls a thiscall function without arguments and checks what the caller relies on: esp, ebx, esi, edi, ebp
// and an empty x87 stack. Returns al, or -1 if one of them changed.
extern "C" int CallChecked(void* fn, void* self);
asm(R"(
.globl _CallChecked
_CallChecked:
    push ebp; push ebx; push esi; push edi
    mov ecx, [esp+24]
    mov eax, [esp+20]
    mov ebx, 0x11111111; mov esi, 0x22222222; mov edi, 0x33333333; mov ebp, esp
    call eax
    mov edx, esp
    mov esp, ebp
    movzx eax, al
    cmp edx, ebp;        jne 1f
    cmp ebx, 0x11111111; jne 1f
    cmp esi, 0x22222222; jne 1f
    cmp edi, 0x33333333; jne 1f
    jmp 2f
1:  mov eax, -1
2:  pop edi; pop esi; pop ebx; pop ebp
    ret
)");
// Jumps into the middle of the trade loop with the frame it expects: [esp+0x10] = position in the partner list.
extern "C" void RunLoopPiece(void* at, void* frame);
asm(R"(
.globl _RunLoopPiece
_RunLoopPiece:
    mov eax, [esp+4]
    mov esp, [esp+8]
    jmp eax
)");

struct Entry { uint32_t a, key; float attitude; };
struct Table { uint8_t pad[0x104]; uint32_t count; Entry* entries; };
struct Relation { uint8_t pad[8]; uint32_t key; uint8_t pad2[8]; Table* table; };
static_assert(sizeof(Entry) == 12 && offsetof(Table, entries) == 0x108 && offsetof(Relation, table) == 0x14, "layout");

static bool x87Empty() { uint8_t env[28]; asm volatile("fnstenv %0\n fldenv %0" : "=m"(env)); return *(uint16_t*)(env + 8) == 0xFFFF; }

int main(int argc, char** argv) {
    const bool fix = argc > 1 && !strcmp(argv[1], "fix");
    if (fix && !LoadLibraryW(L"dinput8.dll")) { printf("dinput8.dll not loaded\n"); return 99; }
    HMODULE m = LoadLibraryExW(L"empire.retail.dll", nullptr, DONT_RESOLVE_DLL_REFERENCES);
    if (!m) { printf("engine load failed %lu\n", GetLastError()); return 99; }
    g_eng = (uint8_t*)m;
    if (fix) { GetProcAddress(m, "entry_point"); Sleep(300); }
    AddVectoredExceptionHandler(1, OnException);
    printf("engine at %p, %s\n", m, fix ? "with TWS2-Fixing-Project" : "vanilla");
    int bad = 0;
    void* fFriendly = g_eng + 0x00B18A20; void* fNeutral = g_eng + 0x00B25870;

    float qnan, snan; uint32_t q = 0x7FC00000, s = 0x7F800001; memcpy(&qnan, &q, 4); memcpy(&snan, &s, 4);
    const float vals[] = { -1.0f, -0.5f, nextafterf(-0.25f, -1.0f), -0.25f, nextafterf(-0.25f, 0.0f), -0.0f, 0.0f, 0.1f,
                           nextafterf(0.25f, 0.0f), 0.25f, nextafterf(0.25f, 1.0f), 0.5f, 1.0f, 100.0f, INFINITY, -INFINITY,
                           1e-40f, qnan, snan };
    int same = 0, n = 0;
    Entry e[3] = { { 0, 0x100, 0.9f }, { 0, 0x200, 0.0f }, { 0, 0x300, -0.9f } };
    static Table t; t.count = 3; t.entries = e;
    static Relation r; r.key = 0x200; r.table = &t;
    for (float v : vals) {
        e[1].attitude = v; n += 2;
        int a = CallChecked(fFriendly, &r), b = CallChecked(fNeutral, &r);
        int wantA = v >= 0.25f, wantB = v >= -0.25f && v <= 0.25f;
        bool ok = a == wantA && b == wantB && x87Empty();
        if (ok) same += 2; else { bad++; printf("attitude %g: friendly %d (want %d), neutral %d (want %d)\n", v, a, wantA, b, wantB); }
    }
    printf("attitudes present: %d of %d answers right, registers and stacks intact\n", same, n);

    // no entry for the partner: absent key, and an empty table
    for (int c = 0; c < 4; c++) {
        Relation g = r; Table empty = {}; g.key = 0x999; if (c & 1) g.table = &empty;
        void* fn = c & 2 ? fNeutral : fFriendly; volatile int res = -2;
        g_code = 0;
        if (!setjmp(g_jmp)) { g_armed = true; res = CallChecked(fn, &g); g_armed = false; }
        const char* name = c & 2 ? "FUN_10b25870 (neutral)" : "FUN_10b18a20 (friendly)";
        if (g_code) printf("%s, %s: crash %08X at %08X reading %08X\n", name, c & 1 ? "empty table" : "no entry", g_code, g_eip, g_addr);
        else printf("%s, %s: answers %d\n", name, c & 1 ? "empty table" : "no entry", res);
        bool ok = fix ? (!g_code && res == 0 && x87Empty()) : (g_code == EXCEPTION_ACCESS_VIOLATION && g_eip == 0x10288E80 && g_addr == 8);
        if (!ok) bad++;
    }

    // the trade loop itself, from 0x109E307E: next partner = 0x109E30F6, go on with this one = 0x109E309C
    DWORD old; uint8_t* loop = g_eng + 0x009E307E;
    VirtualProtect(loop, 0x80, PAGE_EXECUTE_READWRITE, &old);
    g_eng[0x009E309C] = 0xCC; g_eng[0x009E30F6] = 0xCC;
    FlushInstructionCache(GetCurrentProcess(), loop, 0x80);
    static uint8_t stack[65536];
    struct { const char* what; bool present; float v; uint32_t want; } runs[] = {
        { "friendly partner", true, 0.6f, 0x109E309C }, { "neutral partner", true, 0.0f, 0x109E309C },
        { "hostile partner", true, -0.6f, 0x109E30F6 }, { "destroyed partner", false, 0.0f, fix ? 0x109E30F6u : 0x10288E80u } };
    for (auto& x : runs) {
        Relation g = r; g.key = x.present ? 0x200 : 0x999; e[1].attitude = x.v;
        Relation* list[1] = { &g }; Relation** pos = list;
        uint8_t* frame = stack + 60000; memset(frame, 0, 0x100); memcpy(frame + 0x10, &pos, 4);
        g_code = 0;
        if (!setjmp(g_jmp)) { g_armed = true; RunLoopPiece(loop, frame); }
        bool ok = g_eip == x.want; if (!ok) bad++;
        printf("trade loop, %-18s -> %08X %s%s\n", x.what, g_eip,
               g_eip == 0x109E309C ? "considers it" : g_eip == 0x109E30F6 ? "next partner" : g_eip == 0x10288E80 ? "CRASH (reads address 8)" : "?",
               ok ? "" : "  UNEXPECTED");
    }
    printf("%s: %d failures\n", fix ? "fix" : "vanilla", bad);
    fflush(stdout); ExitProcess(bad);
}
