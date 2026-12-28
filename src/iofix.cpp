// SunsetIOFix - paces Sunset Overdrive's asset streaming reads so a fast SSD
// does not dump hundreds of texture loads into a single frame.
// Loaded as a proxy XInput9_1_0.dll (forwards all calls to the system copy).
#define WIN32_LEAN_AND_MEAN
#include <windows.h>
#include <xinput.h>
#include <stdio.h>
#include <string.h>
#include <wchar.h>
#include <unordered_map>
#include <unordered_set>
#include "MinHook.h"

// ---------------------------------------------------------------- config
static int    g_enabled      = 1;
static double g_rateBps      = 150.0 * 1024 * 1024; // bytes per second
static double g_burstBytes   = 16.0 * 1024 * 1024;
static double g_minLatencyS  = 0.0;
static int    g_onlyArchive  = 1;
static int    g_throttleMain = 0;
static int    g_logLevel     = 1;
static int    g_ioPriority   = 0;  // 1 = lower streaming thread priority to BELOW_NORMAL

static DWORD  g_mainTid = 0;
static wchar_t g_dir[MAX_PATH];

// ---------------------------------------------------------------- log
static CRITICAL_SECTION g_logCs;
static FILE* g_log = nullptr;
static LARGE_INTEGER g_qpf, g_qp0;
static double Now() { LARGE_INTEGER t; QueryPerformanceCounter(&t); return double(t.QuadPart - g_qp0.QuadPart) / double(g_qpf.QuadPart); }
static void Log(const char* fmt, ...) {
    if (!g_logLevel || !g_log) return;
    EnterCriticalSection(&g_logCs);
    fprintf(g_log, "%10.3f [%5lu] ", Now(), GetCurrentThreadId());
    va_list a; va_start(a, fmt); vfprintf(g_log, fmt, a); va_end(a);
    fputc('\n', g_log); fflush(g_log);
    LeaveCriticalSection(&g_logCs);
}

// ---------------------------------------------------------------- tracked handles
static SRWLOCK g_hLock = SRWLOCK_INIT;
static std::unordered_set<HANDLE>* g_handles;
static volatile LONG g_handleCount = 0;
static bool IsTracked(HANDLE h) {
    if (!g_onlyArchive) return true;
    if (g_handleCount == 0) return false;
    AcquireSRWLockShared(&g_hLock);
    bool r = g_handles->count(h) != 0;
    ReleaseSRWLockShared(&g_hLock);
    return r;
}
static void Track(HANDLE h) {
    AcquireSRWLockExclusive(&g_hLock);
    if (g_handles->insert(h).second) InterlockedIncrement(&g_handleCount);
    ReleaseSRWLockExclusive(&g_hLock);
}
static void Untrack(HANDLE h) {
    if (g_handleCount == 0) return;
    AcquireSRWLockExclusive(&g_hLock);
    if (g_handles->erase(h)) InterlockedDecrement(&g_handleCount);
    ReleaseSRWLockExclusive(&g_hLock);
}

// ---------------------------------------------------------------- stats
static volatile LONG64 st_bytes = 0, st_reqs = 0, st_mainReqs = 0, st_delayedUs = 0, st_maxDelayUs = 0;
static volatile LONG64 st_rfx = 0, st_rf = 0, st_gor = 0, st_syncOv = 0;
// per-frame counters (reset at Present)
static volatile LONG64 fr_ioBytes = 0, fr_ioReads = 0, fr_ioMain = 0, fr_paceUs = 0;
static volatile LONG64 fr_tex = 0, fr_texBytes = 0, fr_texUs = 0, fr_texMaxUs = 0, fr_buf = 0, fr_bufUs = 0, fr_sh = 0, fr_shUs = 0, fr_upd = 0, fr_updUs = 0;
static double st_last = 0;
static SRWLOCK g_threadsLock = SRWLOCK_INIT;
static std::unordered_set<DWORD>* g_threads;
static void NoteThread(const char* api) {
    DWORD tid = GetCurrentThreadId();
    AcquireSRWLockExclusive(&g_threadsLock);
    bool isNew = g_threads->insert(tid).second;
    ReleaseSRWLockExclusive(&g_threadsLock);
    if (isNew) {
        Log("streaming thread %lu first seen via %s%s (priority %d)", tid, api, tid == g_mainTid ? " [MAIN THREAD]" : "", GetThreadPriority(GetCurrentThread()));
        if (g_ioPriority && tid != g_mainTid) SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    }
}
static void MaybeReport() {
    if (g_logLevel < 1) return;
    double n = Now();
    if (n - st_last < 10.0) return;
    static volatile LONG busy = 0;
    if (InterlockedExchange(&busy, 1)) return;
    double dt = n - st_last; st_last = n;
    LONG64 b = InterlockedExchange64(&st_bytes, 0), r = InterlockedExchange64(&st_reqs, 0);
    LONG64 m = InterlockedExchange64(&st_mainReqs, 0), d = InterlockedExchange64(&st_delayedUs, 0), mx = InterlockedExchange64(&st_maxDelayUs, 0);
    LONG64 a1 = InterlockedExchange64(&st_rfx, 0), a2 = InterlockedExchange64(&st_rf, 0), a3 = InterlockedExchange64(&st_gor, 0), a4 = InterlockedExchange64(&st_syncOv, 0);
    if (r) Log("IO   last %.0fs: %lld reads, %.1f MB (%.1f MB/s), main-thread reads %lld, pacing delay %.1f ms (max %.2f ms) | ReadFileEx %lld ReadFile %lld (sync-completed overlapped %lld) GetOverlappedResult %lld",
               dt, r, b / 1048576.0, b / 1048576.0 / dt, m, d / 1000.0, mx / 1000.0, a1, a2, a4, a3);
    busy = 0;
}

// ---------------------------------------------------------------- pacing
static SRWLOCK g_paceLock = SRWLOCK_INIT;
static double g_nextFree = 0;
static thread_local HANDLE t_timer = nullptr;
static void PreciseSleep(double s) {
    if (s <= 0) return;
    if (!t_timer) {
        t_timer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002 /*HIGH_RESOLUTION*/, TIMER_ALL_ACCESS);
        if (!t_timer) t_timer = CreateWaitableTimerW(nullptr, TRUE, nullptr);
    }
    if (t_timer) {
        LARGE_INTEGER due; due.QuadPart = -(LONGLONG)(s * 1e7);
        if (SetWaitableTimer(t_timer, &due, 0, nullptr, nullptr, FALSE)) { WaitForSingleObject(t_timer, INFINITE); return; }
    }
    Sleep((DWORD)(s * 1000.0 + 0.5));
}
static void Pace(DWORD bytes) {
    InterlockedAdd64(&st_bytes, bytes);
    InterlockedIncrement64(&st_reqs);
    InterlockedAdd64(&fr_ioBytes, bytes);
    InterlockedIncrement64(&fr_ioReads);
    bool main = GetCurrentThreadId() == g_mainTid;
    if (main) { InterlockedIncrement64(&st_mainReqs); InterlockedIncrement64(&fr_ioMain); }
    MaybeReport();
    if (!g_enabled || (main && !g_throttleMain)) return;
    double now = Now(), wait;
    AcquireSRWLockExclusive(&g_paceLock);
    double t = g_nextFree;
    double floor = now - g_burstBytes / g_rateBps;   // allow a burst after idle time
    if (t < floor) t = floor;
    t += double(bytes) / g_rateBps;
    g_nextFree = t;
    ReleaseSRWLockExclusive(&g_paceLock);
    wait = (t - now);
    if (wait < 0) wait = 0;
    wait += g_minLatencyS;
    if (wait > 0.0002) {
        if (wait > 0.25) wait = 0.25; // never stall a request for more than 250 ms
        PreciseSleep(wait);
        LONG64 us = (LONG64)(wait * 1e6);
        InterlockedAdd64(&st_delayedUs, us);
        InterlockedAdd64(&fr_paceUs, us);
        LONG64 old;
        while ((old = st_maxDelayUs) < us && InterlockedCompareExchange64(&st_maxDelayUs, us, old) != old) {}
    }
}

// ---------------------------------------------------------------- hooks
typedef HANDLE (WINAPI* CreateFileW_t)(LPCWSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef HANDLE (WINAPI* CreateFileA_t)(LPCSTR, DWORD, DWORD, LPSECURITY_ATTRIBUTES, DWORD, DWORD, HANDLE);
typedef BOOL (WINAPI* CloseHandle_t)(HANDLE);
typedef BOOL (WINAPI* ReadFile_t)(HANDLE, LPVOID, DWORD, LPDWORD, LPOVERLAPPED);
typedef BOOL (WINAPI* ReadFileEx_t)(HANDLE, LPVOID, DWORD, LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE);
typedef BOOL (WINAPI* GetOverlappedResult_t)(HANDLE, LPOVERLAPPED, LPDWORD, BOOL);
static CreateFileW_t o_CreateFileW; static CreateFileA_t o_CreateFileA; static CloseHandle_t o_CloseHandle;
static ReadFile_t o_ReadFile; static ReadFileEx_t o_ReadFileEx; static GetOverlappedResult_t o_GetOverlappedResult;

static bool PathIsArchiveW(LPCWSTR p) {
    if (!p) return false;
    wchar_t buf[1024]; size_t n = wcslen(p); if (n >= 1024) n = 1023;
    for (size_t i = 0; i < n; i++) buf[i] = towlower(p[i]); buf[n] = 0;
    return wcsstr(buf, L"assets_archive") != nullptr;
}
static bool PathIsArchiveA(LPCSTR p) {
    if (!p) return false;
    char buf[1024]; size_t n = strlen(p); if (n >= 1024) n = 1023;
    for (size_t i = 0; i < n; i++) buf[i] = (char)tolower((unsigned char)p[i]); buf[n] = 0;
    return strstr(buf, "assets_archive") != nullptr;
}
static HANDLE WINAPI h_CreateFileW(LPCWSTR p, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t) {
    HANDLE h = o_CreateFileW(p, a, s, sa, c, f, t);
    if (h != INVALID_HANDLE_VALUE && PathIsArchiveW(p)) { Track(h); if (g_logLevel >= 2) Log("open %ls flags=0x%lx -> %p", p, f, h); }
    return h;
}
static HANDLE WINAPI h_CreateFileA(LPCSTR p, DWORD a, DWORD s, LPSECURITY_ATTRIBUTES sa, DWORD c, DWORD f, HANDLE t) {
    HANDLE h = o_CreateFileA(p, a, s, sa, c, f, t);
    if (h != INVALID_HANDLE_VALUE && PathIsArchiveA(p)) { Track(h); if (g_logLevel >= 2) Log("open %s flags=0x%lx -> %p", p, f, h); }
    return h;
}
static BOOL WINAPI h_CloseHandle(HANDLE h) { Untrack(h); return o_CloseHandle(h); }

// ReadFileEx: wrap the completion routine; the delay runs on the streaming
// thread inside its alertable wait, so the game's frame thread never waits.
static SRWLOCK g_ovLock = SRWLOCK_INIT;
static std::unordered_map<LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE>* g_ovMap;
static std::unordered_set<LPOVERLAPPED>* g_ovPending;
static VOID CALLBACK PacedCompletion(DWORD err, DWORD bytes, LPOVERLAPPED ov) {
    LPOVERLAPPED_COMPLETION_ROUTINE r = nullptr;
    AcquireSRWLockExclusive(&g_ovLock);
    auto it = g_ovMap->find(ov);
    if (it != g_ovMap->end()) { r = it->second; g_ovMap->erase(it); }
    ReleaseSRWLockExclusive(&g_ovLock);
    if (err == 0 && bytes) Pace(bytes);
    if (r) r(err, bytes, ov);
}
static BOOL WINAPI h_ReadFileEx(HANDLE h, LPVOID b, DWORD n, LPOVERLAPPED ov, LPOVERLAPPED_COMPLETION_ROUTINE cr) {
    if (!cr || !ov || !IsTracked(h)) return o_ReadFileEx(h, b, n, ov, cr);
    InterlockedIncrement64(&st_rfx);
    NoteThread("ReadFileEx");
    AcquireSRWLockExclusive(&g_ovLock);
    (*g_ovMap)[ov] = cr;
    ReleaseSRWLockExclusive(&g_ovLock);
    BOOL ok = o_ReadFileEx(h, b, n, ov, PacedCompletion);
    if (!ok) {
        AcquireSRWLockExclusive(&g_ovLock);
        g_ovMap->erase(ov);
        ReleaseSRWLockExclusive(&g_ovLock);
    }
    return ok;
}
static BOOL WINAPI h_ReadFile(HANDLE h, LPVOID b, DWORD n, LPDWORD rd, LPOVERLAPPED ov) {
    if (!IsTracked(h)) return o_ReadFile(h, b, n, rd, ov);
    InterlockedIncrement64(&st_rf);
    NoteThread("ReadFile");
    if (ov) {
        AcquireSRWLockExclusive(&g_ovLock);
        g_ovPending->insert(ov);
        ReleaseSRWLockExclusive(&g_ovLock);
        BOOL ok = o_ReadFile(h, b, n, rd, ov);
        if (ok) {
            // completed synchronously: the game will not necessarily call
            // GetOverlappedResult, so pace it here (worker threads only)
            AcquireSRWLockExclusive(&g_ovLock);
            g_ovPending->erase(ov);
            ReleaseSRWLockExclusive(&g_ovLock);
            DWORD got = rd ? *rd : (DWORD)ov->InternalHigh;
            InterlockedIncrement64(&st_syncOv);
            if (got) Pace(got);
        }
        return ok;   // pending reads are paced when the game collects them
    }
    DWORD local = 0;
    if (!rd) rd = &local;
    BOOL ok = o_ReadFile(h, b, n, rd, nullptr);
    if (ok && *rd) Pace(*rd);
    return ok;
}
static BOOL WINAPI h_GetOverlappedResult(HANDLE h, LPOVERLAPPED ov, LPDWORD tr, BOOL wait) {
    BOOL ok = o_GetOverlappedResult(h, ov, tr, wait);
    if (ok && ov && g_handleCount) {
        bool mine = false;
        AcquireSRWLockExclusive(&g_ovLock);
        mine = g_ovPending->erase(ov) != 0;
        ReleaseSRWLockExclusive(&g_ovLock);
        if (mine) { InterlockedIncrement64(&st_gor); if (tr && *tr) Pace(*tr); }
    }
    return ok;
}

// ---------------------------------------------------------------- config
#include "gfx.inc"

static double IniD(const wchar_t* ini, const wchar_t* k, double def) {
    wchar_t b[64]; GetPrivateProfileStringW(L"IOFix", k, L"", b, 64, ini);
    if (!b[0]) return def; return _wtof(b);
}
static void LoadConfig() {
    wchar_t ini[MAX_PATH]; swprintf(ini, MAX_PATH, L"%lsSunsetIOFix.ini", g_dir);
    g_enabled      = (int)IniD(ini, L"Enabled", 1);
    g_rateBps      = IniD(ini, L"MaxMBps", 150) * 1048576.0;
    g_burstBytes   = IniD(ini, L"BurstMB", 16) * 1048576.0;
    g_minLatencyS  = IniD(ini, L"MinLatencyMs", 0) / 1000.0;
    g_onlyArchive  = (int)IniD(ini, L"OnlyAssetArchive", 1);
    g_throttleMain = (int)IniD(ini, L"PaceMainThread", 0);
    g_ioPriority   = (int)IniD(ini, L"LowerStreamingThreadPriority", 0);
    g_logLevel     = (int)IniD(ini, L"Log", 1);
    g_frameLog     = (int)IniD(ini, L"FrameTimeLog", 1);
    g_rbFix        = (int)IniD(ini, L"ReadbackFix", 1);
    g_rbMax        = (UINT)IniD(ini, L"ReadbackMaxBytes", 65536);
    g_rbWaitMs     = IniD(ini, L"ReadbackMaxWaitMs", 8);
    g_renderPrio   = (int)IniD(ini, L"RenderThreadPriority", 2);
    g_loaderPrio   = (int)IniD(ini, L"LoaderThreadPriority", -99);
    g_shaderCache  = (int)IniD(ini, L"ShaderPrecache", 1);
    g_shaderReuse  = (int)IniD(ini, L"ShaderReuse", 1);
    g_archiveScan  = (int)IniD(ini, L"ShaderArchiveScan", 1);
    g_fpsLimit     = IniD(ini, L"FPSLimit", 0);
    g_noGrain      = (int)IniD(ini, L"DisableFilmGrain", 0);
    g_bgBudgetMs   = IniD(ini, L"LoaderBudgetMs", 0);
    g_bgMaxWaitMs  = IniD(ini, L"LoaderMaxWaitMs", 8);
    g_noMBlur      = (int)IniD(ini, L"DisableMotionBlur", 0);
    g_hitchMs      = IniD(ini, L"SpikeThresholdMs", 6);
    g_wide         = (int)IniD(ini, L"Ultrawide", 1);
    g_wideFov      = (int)IniD(ini, L"AdaptiveFOV", 1);
    g_wideBars     = (int)IniD(ini, L"CutsceneBars", 0);
    g_wideHud      = (int)IniD(ini, L"HudWide", 1);
    g_wideMenu     = (int)IniD(ini, L"MenuWide", 1);
    g_hudSpread    = IniD(ini, L"HudSpread", 100);
    if (g_hudSpread < 0) g_hudSpread = 0;
    if (g_hudSpread > 100) g_hudSpread = 100;
    if (g_rateBps < 1048576.0) g_rateBps = 1048576.0;
}

static void Install() {
    if (MH_Initialize() != MH_OK) { Log("MH_Initialize failed"); return; }
    struct { const char* n; LPVOID d; LPVOID* o; } hk[] = {
        { "CreateFileW", (LPVOID)h_CreateFileW, (LPVOID*)&o_CreateFileW },
        { "CreateFileA", (LPVOID)h_CreateFileA, (LPVOID*)&o_CreateFileA },
        { "CloseHandle", (LPVOID)h_CloseHandle, (LPVOID*)&o_CloseHandle },
        { "ReadFile", (LPVOID)h_ReadFile, (LPVOID*)&o_ReadFile },
        { "ReadFileEx", (LPVOID)h_ReadFileEx, (LPVOID*)&o_ReadFileEx },
        { "GetOverlappedResult", (LPVOID)h_GetOverlappedResult, (LPVOID*)&o_GetOverlappedResult },
    };
    for (auto& x : hk) {
        MH_STATUS s = MH_CreateHookApi(L"kernelbase", x.n, x.d, x.o);
        if (s != MH_OK) s = MH_CreateHookApi(L"kernel32", x.n, x.d, x.o);
        Log("hook %-20s %s", x.n, MH_StatusToString(s));
    }
    Log("hooks enabled: %s", MH_StatusToString(MH_EnableHook(MH_ALL_HOOKS)));
    InstallGfx();
}

// ---------------------------------------------------------------- xinput proxy
static HMODULE g_xi;
static FARPROC XI(const char* n) {
    if (!g_xi) {
        wchar_t p[MAX_PATH]; GetSystemDirectoryW(p, MAX_PATH); wcscat(p, L"\\XInput9_1_0.dll");
        g_xi = LoadLibraryW(p);
    }
    return g_xi ? GetProcAddress(g_xi, n) : nullptr;
}
extern "C" {
__declspec(dllexport) DWORD WINAPI XInputGetState(DWORD i, XINPUT_STATE* s) {
    static auto f = (DWORD(WINAPI*)(DWORD, XINPUT_STATE*))XI("XInputGetState");
    return f ? f(i, s) : ERROR_DEVICE_NOT_CONNECTED;
}
__declspec(dllexport) DWORD WINAPI XInputSetState(DWORD i, XINPUT_VIBRATION* v) {
    static auto f = (DWORD(WINAPI*)(DWORD, XINPUT_VIBRATION*))XI("XInputSetState");
    return f ? f(i, v) : ERROR_DEVICE_NOT_CONNECTED;
}
__declspec(dllexport) DWORD WINAPI XInputGetCapabilities(DWORD i, DWORD fl, XINPUT_CAPABILITIES* c) {
    static auto f = (DWORD(WINAPI*)(DWORD, DWORD, XINPUT_CAPABILITIES*))XI("XInputGetCapabilities");
    return f ? f(i, fl, c) : ERROR_DEVICE_NOT_CONNECTED;
}
__declspec(dllexport) DWORD WINAPI XInputGetDSoundAudioDeviceGuids(DWORD i, GUID* r, GUID* c) {
    static auto f = (DWORD(WINAPI*)(DWORD, GUID*, GUID*))XI("XInputGetDSoundAudioDeviceGuids");
    return f ? f(i, r, c) : ERROR_DEVICE_NOT_CONNECTED;
}
}

BOOL WINAPI DllMain(HINSTANCE inst, DWORD reason, LPVOID) {
    if (reason == DLL_PROCESS_ATTACH) {
        DisableThreadLibraryCalls(inst);
        g_mainTid = GetCurrentThreadId();
        QueryPerformanceFrequency(&g_qpf); QueryPerformanceCounter(&g_qp0);
        InitializeCriticalSection(&g_logCs);
        g_handles = new std::unordered_set<HANDLE>(); g_threads = new std::unordered_set<DWORD>();
        g_ovMap = new std::unordered_map<LPOVERLAPPED, LPOVERLAPPED_COMPLETION_ROUTINE>(); g_ovPending = new std::unordered_set<LPOVERLAPPED>(); g_rb = new std::unordered_map<ID3D11Resource*, Shadow>(); g_bgThreads = new std::unordered_set<DWORD>(); g_scKnown = new std::unordered_set<unsigned long long>(); g_scHeld = new std::vector<IUnknown*>(); g_preHashes = new std::unordered_set<unsigned long long>();
        GetModuleFileNameW(nullptr, g_dir, MAX_PATH);
        wchar_t* s = wcsrchr(g_dir, L'\\'); if (s) s[1] = 0;
        LoadConfig();
        if (g_logLevel) { wchar_t lp[MAX_PATH]; swprintf(lp, MAX_PATH, L"%lsSunsetIOFix.log", g_dir); g_log = _wfopen(lp, L"w"); }
        Log("SunsetIOFix 2.7 ultrawide loaded, main thread %lu", g_mainTid);
        Log("config: Enabled=%d MaxMBps=%.0f BurstMB=%.0f MinLatencyMs=%.1f OnlyAssetArchive=%d PaceMainThread=%d LowerStreamingThreadPriority=%d",
            g_enabled, g_rateBps / 1048576.0, g_burstBytes / 1048576.0, g_minLatencyS * 1000.0, g_onlyArchive, g_throttleMain, g_ioPriority);
        Log("config: ReadbackFix=%d ReadbackMaxBytes=%u ReadbackMaxWaitMs=%.1f FrameTimeLog=%d RenderThreadPriority=%d LoaderThreadPriority=%d ShaderPrecache=%d FPSLimit=%.0f LoaderBudgetMs=%.1f LoaderMaxWaitMs=%.0f", g_rbFix, g_rbMax, g_rbWaitMs, g_frameLog, g_renderPrio, g_loaderPrio, g_shaderCache, g_fpsLimit, g_bgBudgetMs, g_bgMaxWaitMs);
        Log("config: Ultrawide=%d AdaptiveFOV=%d CutsceneBars=%d HudWide=%d HudSpread=%.0f MenuWide=%d", g_wide, g_wideFov, g_wideBars, g_wideHud, g_hudSpread, g_wideMenu);
        Install();
    }
    return TRUE;
}
