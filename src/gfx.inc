// ---------------------------------------------------------------- frame-time / D3D11 diagnostics
#include <d3d11.h>
#include <vector>
#include <string>
#include <algorithm>
#include <math.h>
#include <dxgi1_2.h>
static int    g_frameLog = 1;      // 1 = log frame-time spikes and their likely cause
static double g_hitchMs  = 6.0;    // spike = frame longer than average + this
static int    g_rbFix    = 1;      // 1 = GPU->CPU readbacks never block the render thread
static UINT   g_rbMax    = 65536;  // only staging buffers up to this size
static double g_rbWaitMs = 8.0;
static double g_fpsLimit = 0;     // 0 = off; frame limiter for even frame times
static int    g_noGrain = 0;      // 1 = force film grain off (runtime, save untouched)
static int    g_noMBlur = 0;      // 1 = force motion blur off (runtime)
// ApplySettings (RVA 0x286db0) does: cmp byte [prefs+X],0 ; setbe byte [rip+disp] -> "effect disabled" flag.
// We verify that exact code is present (decrypted) before touching the flag, so other exe versions are left alone.
static BYTE* PostFxFlag(DWORD rvaInsn, DWORD rvaFlag) {
    BYTE* b = (BYTE*)GetModuleHandleW(nullptr);
    {
        BYTE* i = b + rvaInsn;
        MEMORY_BASIC_INFORMATION mi{};
        if (!VirtualQuery(i, &mi, sizeof mi) || mi.State != MEM_COMMIT || (mi.Protect & (PAGE_NOACCESS | PAGE_GUARD))) return nullptr;
        if (i[0] != 0x41 || i[1] != 0x38 || i[2] != 0xbc || i[3] != 0x2e || i[8] != 0x0f || i[9] != 0x96 || i[10] != 0x05) return nullptr;
        INT32 disp = *(INT32*)(i + 11);
        if ((DWORD)(rvaInsn + 15 + disp) != rvaFlag) return nullptr;
        return b + rvaFlag;
    }
}
static void ApplyPostFxOverrides() {
    static BYTE *grain = nullptr, *mblur = nullptr; static int tries = 0; static bool logged = false;
    if (!g_noGrain && !g_noMBlur) return;
    if ((!grain && g_noGrain) || (!mblur && g_noMBlur)) {
        if (tries > 20000) { if (!grain && !mblur) return; }
        else if ((++tries & 63) == 1) {
            if (g_noGrain && !grain) grain = PostFxFlag(0x286e99, 0x42aec69);
            if (g_noMBlur && !mblur) mblur = PostFxFlag(0x286e8a, 0x42aec67);
        }
        if (!logged && ((grain || !g_noGrain) && (mblur || !g_noMBlur))) { Log("postfx: film grain off=%d, motion blur off=%d", grain != nullptr, mblur != nullptr); logged = true; }
        if (tries == 20000 && !logged) { tries++; Log("postfx: game code not recognised, film grain/motion blur override skipped"); }
    }
    if (grain) *grain = 1;
    if (mblur) *mblur = 1;
}
static int    g_renderPrio = 2;     // priority for the render (Present) thread, -99 = leave alone
static int    g_loaderPrio = -99;   // priority for background threads that create shaders/textures, -99 = leave alone
static int    g_shaderCache = 1;    // 1 = record shader bytecode and pre-create it at startup
static SRWLOCK g_scLock = SRWLOCK_INIT;
static std::unordered_set<unsigned long long>* g_scKnown;
static FILE* g_scFile = nullptr;
static std::vector<IUnknown*>* g_scHeld;
static volatile LONG64 sc_new = 0, sc_hits = 0, sc_pre = 0;
static std::unordered_set<unsigned long long>* g_preHashes;
#include <unordered_map>
static std::unordered_map<unsigned long long, IUnknown*> g_preObj;
static int g_shaderReuse = 1;      // 1 = hand the game the shader we already created for identical bytecode
static volatile LONG64 sc_reused = 0;
static ID3D11Device* g_scDevice = nullptr;
static int g_archiveScan = 1;
static volatile LONG g_preReady = 0;
static unsigned long long Fnv(const void* p, SIZE_T n, BYTE type) {
    unsigned long long h = 1469598103934665603ULL ^ type; const BYTE* b = (const BYTE*)p;
    for (SIZE_T i = 0; i < n; i++) { h ^= b[i]; h *= 1099511628211ULL; } return h;
}
// Native D3D11 drivers don't de-duplicate shaders: creating the same bytecode again costs full price.
// The precache already created every recorded shader on this device, so give the game that object.
static bool ReuseShader(ID3D11Device* d, BYTE type, const void* code, SIZE_T len, ID3D11ClassLinkage* l, void** out) {
    if (!g_shaderReuse || !g_shaderCache || l || !out || !code || d != g_scDevice) return false;
    unsigned long long h = Fnv(code, len, type);
    AcquireSRWLockShared(&g_scLock);
    auto it = g_preObj.find(h); IUnknown* u = it == g_preObj.end() ? nullptr : it->second;
    if (u) u->AddRef();
    ReleaseSRWLockShared(&g_scLock);
    if (!u) return false;
    *out = u; InterlockedIncrement64(&sc_reused); return true;
}
static void RecordShader(BYTE type, const void* code, SIZE_T len) {
    if (!g_shaderCache || !code || !len || len > 4 * 1024 * 1024) return;
    unsigned long long h = Fnv(code, len, type);
    AcquireSRWLockExclusive(&g_scLock);
    bool isNew = g_scKnown->insert(h).second;
    if (isNew && g_scFile) { DWORD l = (DWORD)len; fwrite(&type, 1, 1, g_scFile); fwrite(&l, 4, 1, g_scFile); fwrite(code, 1, len, g_scFile); fflush(g_scFile); }
    ReleaseSRWLockExclusive(&g_scLock);
    InterlockedIncrement64(isNew ? &sc_new : &sc_hits);
    if (g_preReady) { AcquireSRWLockShared(&g_scLock); bool pre = g_preHashes->count(h) != 0; ReleaseSRWLockShared(&g_scLock); if (pre) InterlockedIncrement64(&sc_pre); }
}
static SRWLOCK g_bgLock = SRWLOCK_INIT; static std::unordered_set<DWORD>* g_bgThreads;
static void NoteBgThread(const char* what) {
    DWORD tid = GetCurrentThreadId();
    AcquireSRWLockExclusive(&g_bgLock); bool isNew = g_bgThreads->insert(tid).second; ReleaseSRWLockExclusive(&g_bgLock);
    if (!isNew) return;
    int before = GetThreadPriority(GetCurrentThread());
    if (g_loaderPrio != -99) SetThreadPriority(GetCurrentThread(), g_loaderPrio);
    Log("loader thread %lu first seen via %s (priority %d -> %d)", tid, what, before, GetThreadPriority(GetCurrentThread()));
}
    // wait this long for fresh GPU data before using the previous result
struct SrwMutex { SRWLOCK l = SRWLOCK_INIT; void lock() { AcquireSRWLockExclusive(&l); } void unlock() { ReleaseSRWLockExclusive(&l); } };
template<class M> struct LockG { M& m; LockG(M& x) : m(x) { m.lock(); } ~LockG() { m.unlock(); } };
struct Shadow { std::vector<BYTE> data; UINT size = 0; bool valid = false; bool mappedShadow = false; };
static SrwMutex g_rbLock;
static std::unordered_map<ID3D11Resource*, Shadow>* g_rb;
static volatile LONG64 rb_fresh = 0, rb_shadow = 0, rb_block = 0, rb_harvest = 0;
static volatile DWORD g_presentTid = 0;
static volatile LONG64 fr_texBg = 0, fr_texBgUs = 0, fr_shBg = 0, fr_shBgUs = 0, fr_mapUs = 0;
static double g_lastPresent = 0, g_avgDt = 0, g_presentDur = 0, g_winStart = 0, g_worst = 0;
static std::vector<float> g_winDt;
static long g_frames = 0, g_hitches = 0, g_hitchLogged = 0, g_winFrames = 0, g_winHitch = 0;
static long g_cause[7];
static const char* kCause[7] = { "streaming I/O on game thread", "texture/buffer creation", "shader creation", "Map/Update stall", "Present/GPU wait", "unknown (CPU / game logic)", "background shader/texture creation (loader)" };

static inline bool OnRenderThread() { DWORD t = g_presentTid; return t == 0 || t == GetCurrentThreadId(); }
static inline void AddMax(volatile LONG64* m, LONG64 v) { LONG64 o; while ((o = *m) < v && InterlockedCompareExchange64(m, v, o) != o) {} }
// Loader budget: on native D3D11 the driver serialises resource creation with the render thread, so a
// burst of hundreds of CreateTexture2D calls on the streaming thread stalls the frame (traversal spikes).
// We let background threads spend at most g_bgBudgetMs per frame creating resources; past that they
// wait for the next Present (max g_bgMaxWaitMs), spreading the burst over several frames.
static double g_bgBudgetMs = 0, g_bgMaxWaitMs = 8;
static volatile LONG64 g_bgFrameUs = 0, g_frameNo = 0, bt_waits = 0, bt_timeouts = 0, bt_waitUs = 0;
static thread_local bool t_noThrottle = false;
static volatile LONG g_renderIdle = 0;   // 1 while the render thread sleeps in the FPS limiter (free time for the loader)
static volatile LONG64 bt_idleUs = 0;
static double Now();
static thread_local double t_bypassUntil = 0;
static inline void BgThrottle() {
    if (g_bgBudgetMs <= 0 || t_noThrottle || g_presentTid == 0) return;
    if (GetCurrentThreadId() == g_mainTid) return;  // never hold the game's main thread: the render thread waits on it
    if (g_renderIdle) return;                       // render thread is idle: creating now costs the frame nothing
    if (g_bgFrameUs < (LONG64)(g_bgBudgetMs * 1000.0)) return;
    double t0 = Now();
    if (t0 < t_bypassUntil) return;
    if (g_lastPresent > 0 && t0 - g_lastPresent > 0.05) return;   // loading screen / long frame: don't slow loading                 // this thread recently blocked the frame: leave it alone for a while
    LONG64 f = g_frameNo; double lim = g_bgMaxWaitMs / 1000.0;
    while (g_frameNo == f && !g_renderIdle) {
        if (Now() - t0 > lim) {                     // no frame came: the render thread is probably waiting for us
            InterlockedIncrement64(&bt_timeouts); t_bypassUntil = Now() + 2.0; break;
        }
        SwitchToThread();
    }
    InterlockedIncrement64(&bt_waits); InterlockedAdd64(&bt_waitUs, (LONG64)((Now() - t0) * 1e6));
}

typedef HRESULT (STDMETHODCALLTYPE* CreateTexture2D_t)(ID3D11Device*, const D3D11_TEXTURE2D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture2D**);
typedef HRESULT (STDMETHODCALLTYPE* CreateTexture3D_t)(ID3D11Device*, const D3D11_TEXTURE3D_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Texture3D**);
typedef HRESULT (STDMETHODCALLTYPE* CreateBuffer_t)(ID3D11Device*, const D3D11_BUFFER_DESC*, const D3D11_SUBRESOURCE_DATA*, ID3D11Buffer**);
typedef HRESULT (STDMETHODCALLTYPE* CreateShader_t)(ID3D11Device*, const void*, SIZE_T, ID3D11ClassLinkage*, void**);
typedef HRESULT (STDMETHODCALLTYPE* Map_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT, D3D11_MAP, UINT, D3D11_MAPPED_SUBRESOURCE*);
typedef void (STDMETHODCALLTYPE* Unmap_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT);
typedef void (STDMETHODCALLTYPE* CopyResource_t)(ID3D11DeviceContext*, ID3D11Resource*, ID3D11Resource*);
typedef void (STDMETHODCALLTYPE* CopySubresourceRegion_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT, UINT, UINT, UINT, ID3D11Resource*, UINT, const D3D11_BOX*);
typedef void (STDMETHODCALLTYPE* CopyStructureCount_t)(ID3D11DeviceContext*, ID3D11Buffer*, UINT, ID3D11UnorderedAccessView*);
typedef void (STDMETHODCALLTYPE* UpdateSubresource_t)(ID3D11DeviceContext*, ID3D11Resource*, UINT, const D3D11_BOX*, const void*, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE* Present_t)(IDXGISwapChain*, UINT, UINT);
typedef HRESULT (STDMETHODCALLTYPE* Present1_t)(IDXGISwapChain1*, UINT, UINT, const DXGI_PRESENT_PARAMETERS*);
typedef HRESULT (STDMETHODCALLTYPE* CreateSwapChain_t)(IDXGIFactory*, IUnknown*, DXGI_SWAP_CHAIN_DESC*, IDXGISwapChain**);
typedef HRESULT (STDMETHODCALLTYPE* CreateSwapChainForHwnd_t)(IDXGIFactory2*, IUnknown*, HWND, const DXGI_SWAP_CHAIN_DESC1*, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC*, IDXGIOutput*, IDXGISwapChain1**);
typedef HRESULT (WINAPI* CreateDXGIFactory1_t)(REFIID, void**);
typedef HRESULT (WINAPI* D3D11CreateDevice_t)(IDXGIAdapter*, D3D_DRIVER_TYPE, HMODULE, UINT, const D3D_FEATURE_LEVEL*, UINT, UINT, ID3D11Device**, D3D_FEATURE_LEVEL*, ID3D11DeviceContext**);

static CreateTexture2D_t o_CreateTexture2D; static CreateTexture3D_t o_CreateTexture3D; static CreateBuffer_t o_CreateBuffer;
static CreateShader_t o_CreateVS, o_CreatePS, o_CreateCS, o_CreateGS, o_CreateHS, o_CreateDS;
static Map_t o_Map; static Unmap_t o_Unmap; static CopyResource_t o_CopyResource; static CopySubresourceRegion_t o_CopySubresourceRegion; static CopyStructureCount_t o_CopyStructureCount; static UpdateSubresource_t o_UpdateSubresource;
static Present_t o_Present; static Present1_t o_Present1;
static volatile LONG64 g_presentCalls = 0;
static Present_t g_realPresent; static Present1_t g_realPresent1; static thread_local int t_inPresent = 0;
static CreateSwapChain_t o_CreateSwapChain; static CreateSwapChainForHwnd_t o_CreateSwapChainForHwnd;
static CreateDXGIFactory1_t o_CreateDXGIFactory1; static D3D11CreateDevice_t o_D3D11CreateDevice;

static void HookV(void* obj, int slot, LPVOID det, LPVOID* orig, const char* name) {
    if (*orig) return;
    void* target = (*(void***)obj)[slot];
    MH_STATUS s = MH_CreateHook(target, det, orig);
    if (s == MH_OK) s = MH_EnableHook(target);
    Log("hook %-22s %s", name, MH_StatusToString(s));
}

#define TIMED(counterN, counterUs, bgN, bgUs, call) \
    if (!OnRenderThread()) BgThrottle(); \
    double _t0 = Now(); auto _r = call; LONG64 _us = (LONG64)((Now() - _t0) * 1e6); \
    if (OnRenderThread()) { InterlockedIncrement64(&counterN); InterlockedAdd64(&counterUs, _us); } \
    else { InterlockedIncrement64(&bgN); InterlockedAdd64(&bgUs, _us); if (!t_noThrottle && !g_renderIdle) InterlockedAdd64(&g_bgFrameUs, _us); NoteBgThread(#call); } return _r;

static HRESULT STDMETHODCALLTYPE h_CreateTexture2D(ID3D11Device* d, const D3D11_TEXTURE2D_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture2D** out) {
    if (!OnRenderThread()) BgThrottle();
    double t0 = Now(); HRESULT r = o_CreateTexture2D(d, desc, init, out); LONG64 us = (LONG64)((Now() - t0) * 1e6);
    if (OnRenderThread()) { InterlockedIncrement64(&fr_tex); InterlockedAdd64(&fr_texUs, us); AddMax(&fr_texMaxUs, us); if (desc) InterlockedAdd64(&fr_texBytes, (LONG64)desc->Width * desc->Height * desc->ArraySize); }
    else { InterlockedIncrement64(&fr_texBg); InterlockedAdd64(&fr_texBgUs, us); if (!t_noThrottle && !g_renderIdle) InterlockedAdd64(&g_bgFrameUs, us); NoteBgThread("CreateTexture2D"); }
    return r;
}
static HRESULT STDMETHODCALLTYPE h_CreateTexture3D(ID3D11Device* d, const D3D11_TEXTURE3D_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Texture3D** out) {
    TIMED(fr_tex, fr_texUs, fr_texBg, fr_texBgUs, o_CreateTexture3D(d, desc, init, out))
}
static HRESULT STDMETHODCALLTYPE h_CreateBuffer(ID3D11Device* d, const D3D11_BUFFER_DESC* desc, const D3D11_SUBRESOURCE_DATA* init, ID3D11Buffer** out) {
    TIMED(fr_buf, fr_bufUs, fr_texBg, fr_texBgUs, o_CreateBuffer(d, desc, init, out))
}
static HRESULT STDMETHODCALLTYPE h_CreateVS(ID3D11Device* d, const void* b, SIZE_T n, ID3D11ClassLinkage* l, void** o) { RecordShader(1, b, n); if (ReuseShader(d, 1, b, n, l, o)) return S_OK; TIMED(fr_sh, fr_shUs, fr_shBg, fr_shBgUs, o_CreateVS(d, b, n, l, o)) }
static HRESULT STDMETHODCALLTYPE h_CreatePS(ID3D11Device* d, const void* b, SIZE_T n, ID3D11ClassLinkage* l, void** o) { RecordShader(2, b, n); if (ReuseShader(d, 2, b, n, l, o)) return S_OK; TIMED(fr_sh, fr_shUs, fr_shBg, fr_shBgUs, o_CreatePS(d, b, n, l, o)) }
static HRESULT STDMETHODCALLTYPE h_CreateCS(ID3D11Device* d, const void* b, SIZE_T n, ID3D11ClassLinkage* l, void** o) { RecordShader(3, b, n); if (ReuseShader(d, 3, b, n, l, o)) return S_OK; TIMED(fr_sh, fr_shUs, fr_shBg, fr_shBgUs, o_CreateCS(d, b, n, l, o)) }
static HRESULT STDMETHODCALLTYPE h_CreateGS(ID3D11Device* d, const void* b, SIZE_T n, ID3D11ClassLinkage* l, void** o) { RecordShader(4, b, n); if (ReuseShader(d, 4, b, n, l, o)) return S_OK; TIMED(fr_sh, fr_shUs, fr_shBg, fr_shBgUs, o_CreateGS(d, b, n, l, o)) }
static long g_slowMapLogged = 0;
// Returns ByteWidth if r is a small STAGING buffer with CPU read access, else 0.
static UINT SmallStagingReadBuffer(ID3D11Resource* r) {
    D3D11_RESOURCE_DIMENSION dim; r->GetType(&dim);
    if (dim != D3D11_RESOURCE_DIMENSION_BUFFER) return 0;
    ID3D11Buffer* b = nullptr; D3D11_BUFFER_DESC d = {};
    if (FAILED(r->QueryInterface(__uuidof(ID3D11Buffer), (void**)&b)) || !b) return 0;
    b->GetDesc(&d); b->Release();
    if (d.Usage != D3D11_USAGE_STAGING || !(d.CPUAccessFlags & D3D11_CPU_ACCESS_READ) || d.ByteWidth == 0 || d.ByteWidth > g_rbMax) return 0;
    return d.ByteWidth;
}
static void STDMETHODCALLTYPE h_Unmap(ID3D11DeviceContext* c, ID3D11Resource* r, UINT s) {
    if (g_rbFix && r) {
        LockG<SrwMutex> g(g_rbLock);
        auto it = g_rb->find(r);
        if (it != g_rb->end() && it->second.mappedShadow) { it->second.mappedShadow = false; return; } // we never really mapped it
    }
    o_Unmap(c, r, s);
}
// Before the game overwrites a readback buffer, grab the previous (finished) result without waiting.
static void Harvest(ID3D11DeviceContext* c, ID3D11Resource* dst) {
    if (!g_rbFix || !dst) return;
    {
        LockG<SrwMutex> g(g_rbLock);
        auto it = g_rb->find(dst);
        if (it == g_rb->end() || it->second.mappedShadow) return;
    }
    D3D11_MAPPED_SUBRESOURCE m = {};
    if (SUCCEEDED(o_Map(c, dst, 0, D3D11_MAP_READ, D3D11_MAP_FLAG_DO_NOT_WAIT, &m))) {
        LockG<SrwMutex> g(g_rbLock);
        Shadow& sh = (*g_rb)[dst];
        if (sh.size && m.pData) { memcpy(sh.data.data(), m.pData, sh.size); sh.valid = true; InterlockedIncrement64(&rb_harvest); }
        o_Unmap(c, dst, 0);
    }
}
static void STDMETHODCALLTYPE h_CopyResource(ID3D11DeviceContext* c, ID3D11Resource* dst, ID3D11Resource* src) { Harvest(c, dst); o_CopyResource(c, dst, src); }
static void STDMETHODCALLTYPE h_CopySubresourceRegion(ID3D11DeviceContext* c, ID3D11Resource* dst, UINT ds, UINT x, UINT y, UINT z, ID3D11Resource* src, UINT ss, const D3D11_BOX* b) { Harvest(c, dst); o_CopySubresourceRegion(c, dst, ds, x, y, z, src, ss, b); }
static void STDMETHODCALLTYPE h_CopyStructureCount(ID3D11DeviceContext* c, ID3D11Buffer* dst, UINT off, ID3D11UnorderedAccessView* uav) { Harvest(c, dst); o_CopyStructureCount(c, dst, off, uav); }
static const char* kMapType[] = { "?", "READ", "WRITE", "READ_WRITE", "WRITE_DISCARD", "WRITE_NO_OVERWRITE" };
static void DescribeResource(ID3D11Resource* r, char* out, size_t n) {
    D3D11_RESOURCE_DIMENSION dim = D3D11_RESOURCE_DIMENSION_UNKNOWN; r->GetType(&dim);
    if (dim == D3D11_RESOURCE_DIMENSION_BUFFER) {
        ID3D11Buffer* b = nullptr; D3D11_BUFFER_DESC d = {};
        if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Buffer), (void**)&b)) && b) { b->GetDesc(&d); b->Release(); }
        snprintf(out, n, "Buffer %u bytes usage=%u bind=0x%x cpu=0x%x misc=0x%x", d.ByteWidth, d.Usage, d.BindFlags, d.CPUAccessFlags, d.MiscFlags);
    } else if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
        ID3D11Texture2D* t = nullptr; D3D11_TEXTURE2D_DESC d = {};
        if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture2D), (void**)&t)) && t) { t->GetDesc(&d); t->Release(); }
        snprintf(out, n, "Tex2D %ux%u mips=%u arr=%u fmt=%u usage=%u bind=0x%x cpu=0x%x misc=0x%x", d.Width, d.Height, d.MipLevels, d.ArraySize, d.Format, d.Usage, d.BindFlags, d.CPUAccessFlags, d.MiscFlags);
    } else if (dim == D3D11_RESOURCE_DIMENSION_TEXTURE3D) {
        ID3D11Texture3D* t = nullptr; D3D11_TEXTURE3D_DESC d = {};
        if (SUCCEEDED(r->QueryInterface(__uuidof(ID3D11Texture3D), (void**)&t)) && t) { t->GetDesc(&d); t->Release(); }
        snprintf(out, n, "Tex3D %ux%ux%u fmt=%u usage=%u cpu=0x%x", d.Width, d.Height, d.Depth, d.Format, d.Usage, d.CPUAccessFlags);
    } else snprintf(out, n, "dim=%d", (int)dim);
}
static HRESULT STDMETHODCALLTYPE h_CreateHS(ID3D11Device* d, const void* b, SIZE_T n, ID3D11ClassLinkage* l, void** o) { RecordShader(5, b, n); if (ReuseShader(d, 5, b, n, l, o)) return S_OK; TIMED(fr_sh, fr_shUs, fr_shBg, fr_shBgUs, o_CreateHS(d, b, n, l, o)) }
static HRESULT STDMETHODCALLTYPE h_CreateDS(ID3D11Device* d, const void* b, SIZE_T n, ID3D11ClassLinkage* l, void** o) { RecordShader(6, b, n); if (ReuseShader(d, 6, b, n, l, o)) return S_OK; TIMED(fr_sh, fr_shUs, fr_shBg, fr_shBgUs, o_CreateDS(d, b, n, l, o)) }
// Pre-create every shader the game used in earlier sessions, on a background thread,
// so DXVK has them compiled (it reuses modules by hash) before the game asks for them.
// g_scDevice declared near the top
static CreateShader_t ShaderFn(BYTE type) {
    return type == 1 ? o_CreateVS : type == 2 ? o_CreatePS : type == 3 ? o_CreateCS : type == 4 ? o_CreateGS : type == 5 ? o_CreateHS : type == 6 ? o_CreateDS : nullptr;
}
// our cache types: 1 VS 2 PS 3 CS 4 GS 5 HS 6 DS ; DXBC program types: 0 PS 1 VS 2 GS 3 HS 4 DS 5 CS
static BYTE DxbcType(const BYTE* p, DWORD total) {
    if (total < 32) return 0;
    DWORD nChunks = *(const DWORD*)(p + 28);
    if (nChunks == 0 || nChunks > 64 || 32 + nChunks * 4 > total) return 0;
    for (DWORD i = 0; i < nChunks; i++) {
        DWORD off = *(const DWORD*)(p + 32 + i * 4);
        if (off + 12 > total) return 0;
        if (!memcmp(p + off, "SHEX", 4) || !memcmp(p + off, "SHDR", 4)) {
            DWORD prog = (*(const DWORD*)(p + off + 8) >> 16) & 0xffff;
            static const BYTE map[6] = { 2, 1, 4, 5, 6, 3 };
            return prog < 6 ? map[prog] : 0;
        }
    }
    return 0;
}
static long g_preCount = 0, g_preFail = 0;
static void PreCreate(BYTE type, const BYTE* code, DWORD len) {
    unsigned long long h = Fnv(code, len, type);
    AcquireSRWLockExclusive(&g_scLock); bool isNew = g_preHashes->insert(h).second; ReleaseSRWLockExclusive(&g_scLock);
    if (!isNew) return;
    CreateShader_t fn = ShaderFn(type); void* obj = nullptr;
    if (fn && SUCCEEDED(fn(g_scDevice, code, len, nullptr, &obj)) && obj) { g_scHeld->push_back((IUnknown*)obj); AcquireSRWLockExclusive(&g_scLock); g_preObj[h] = (IUnknown*)obj; ReleaseSRWLockExclusive(&g_scLock); g_preCount++; } else g_preFail++;
}
// First-run warm-up: find the compiled shaders (DXBC) inside the game's own archive
// using assets_archive\layout.csv, and create them before the game needs them.
static void ScanArchive() {
    double t0 = Now();
    wchar_t path[MAX_PATH]; swprintf(path, MAX_PATH, L"%lsassets_archive\\layout.csv", g_dir);
    FILE* f = _wfopen(path, L"rb");
    if (!f) { Log("archive scan: layout.csv not found"); return; }
    struct Item { std::string file; unsigned long long off; DWORD size; };
    std::vector<Item> items; std::unordered_set<std::string> seen;
    static const char* kTypes[] = { "materialgraph", "visualeffect", "atmosphere", "level", "gfx", "material" };
    char line[4096]; bool header = true;
    while (fgets(line, sizeof line, f)) {
        if (header) { header = false; continue; }
        size_t n = strlen(line); while (n && (line[n-1] == '\n' || line[n-1] == '\r')) line[--n] = 0;
        // split from the right: ... ,FileSize,AssetType,BuiltType,Language,Always,Key,RefHash,RefCount,Archive,Offset
        const char* fld[10]; char* e = line + n; int k = 0;
        while (k < 10) { char* c = e; while (c > line && *(c - 1) != ',') c--; fld[k++] = c; if (c == line) break; *(c - 1) = 0; e = c - 1; }
        if (k < 10) continue;
        const char* type = fld[8]; bool want = false;
        for (auto t : kTypes) if (!strcmp(type, t)) want = true;
        if (!want) continue;
        if (!seen.insert(fld[3]).second) continue;          // unique RefHash
        Item it; it.file = fld[1]; it.off = _strtoui64(fld[0], nullptr, 10); it.size = (DWORD)strtoul(fld[9], nullptr, 10);
        if (it.size == 0 || it.size > 64 * 1024 * 1024) continue;
        items.push_back(it);
    }
    fclose(f);
    std::sort(items.begin(), items.end(), [](const Item& a, const Item& b) { return a.file != b.file ? a.file < b.file : a.off < b.off; });
    long blobs = 0; unsigned long long bytes = 0; std::vector<BYTE> buf; std::string cur; HANDLE h = INVALID_HANDLE_VALUE;
    for (auto& it : items) {
        if (it.file != cur) {
            if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
            wchar_t ap[MAX_PATH]; swprintf(ap, MAX_PATH, L"%lsassets_archive\\%hs", g_dir, it.file.c_str());
            h = o_CreateFileW(ap, GENERIC_READ, FILE_SHARE_READ | FILE_SHARE_WRITE, nullptr, OPEN_EXISTING, FILE_FLAG_SEQUENTIAL_SCAN, nullptr);
            cur = it.file;
        }
        if (h == INVALID_HANDLE_VALUE) continue;
        buf.resize(it.size); LARGE_INTEGER li; li.QuadPart = (LONGLONG)it.off; DWORD got = 0;
        if (!SetFilePointerEx(h, li, nullptr, FILE_BEGIN) || !o_ReadFile(h, buf.data(), it.size, &got, nullptr) || got != it.size) continue;
        bytes += got;
        for (DWORD i = 0; i + 32 <= got; i++) {
            if (buf[i] != 'D' || memcmp(&buf[i], "DXBC", 4)) continue;
            DWORD total = *(DWORD*)&buf[i + 24];
            if (*(DWORD*)&buf[i + 20] != 1 || total < 32 || i + total > got) continue;
            BYTE type = DxbcType(&buf[i], total);
            if (type) { blobs++; PreCreate(type, &buf[i], total); i += total - 1; }
        }
    }
    if (h != INVALID_HANDLE_VALUE) CloseHandle(h);
    Log("archive scan: %zu assets, %.1f MB read, %ld shaders found, %ld created (%ld failed) in %.0f ms",
        items.size(), bytes / 1048576.0, blobs, g_preCount, g_preFail, (Now() - t0) * 1000.0);
}
static DWORD WINAPI PrecacheThread(LPVOID) {
    t_noThrottle = true;
    SetThreadPriority(GetCurrentThread(), THREAD_PRIORITY_BELOW_NORMAL);
    wchar_t path[MAX_PATH]; swprintf(path, MAX_PATH, L"%lsSunsetShaderCache.bin", g_dir);
    FILE* f = _wfopen(path, L"rb");
    if (!f) { Log("shader cache: none yet (will be recorded this session)"); if (g_archiveScan) ScanArchive(); g_preReady = 1; return 0; }
    double t0 = Now(); long n = 0, fail = 0; std::vector<BYTE> buf;
    for (;;) {
        BYTE type; DWORD len;
        if (fread(&type, 1, 1, f) != 1 || fread(&len, 4, 1, f) != 1 || len == 0 || len > 4 * 1024 * 1024) break;
        buf.resize(len); if (fread(buf.data(), 1, len, f) != len) break;
        long before = g_preCount, bf = g_preFail;
        PreCreate(type, buf.data(), len);
        n += g_preCount - before; fail += g_preFail - bf;
    }
    fclose(f);
    Log("shader cache: pre-created %ld recorded shaders in %.0f ms (%ld failed)", n, (Now() - t0) * 1000.0, fail);
    if (g_archiveScan) ScanArchive();
    g_preReady = 1;
    return 0;
}
static void PresentWatchdog();
static HRESULT STDMETHODCALLTYPE h_Map(ID3D11DeviceContext* c, ID3D11Resource* r, UINT s, D3D11_MAP t, UINT f, D3D11_MAPPED_SUBRESOURCE* m) {
    void* ra = __builtin_return_address(0);
    PresentWatchdog();
    if (g_rbFix && r && m && t == D3D11_MAP_READ && !(f & D3D11_MAP_FLAG_DO_NOT_WAIT)) {
        UINT size = SmallStagingReadBuffer(r);
        if (size) {
            HRESULT hr2 = o_Map(c, r, s, t, f | D3D11_MAP_FLAG_DO_NOT_WAIT, m);
            if (hr2 == DXGI_ERROR_WAS_STILL_DRAWING && g_rbWaitMs > 0) {   // short bounded wait for fresh data
                double until = Now() + g_rbWaitMs / 1000.0;
                while (hr2 == DXGI_ERROR_WAS_STILL_DRAWING && Now() < until) { YieldProcessor(); SwitchToThread(); hr2 = o_Map(c, r, s, t, f | D3D11_MAP_FLAG_DO_NOT_WAIT, m); }
            }
            LockG<SrwMutex> g(g_rbLock);
            Shadow& sh = (*g_rb)[r];
            if (sh.size != size) { sh.size = size; sh.data.assign(size, 0); sh.valid = false; }
            if (SUCCEEDED(hr2)) {                       // GPU already done: real data
                memcpy(sh.data.data(), m->pData, size); sh.valid = true; sh.mappedShadow = false;
                InterlockedIncrement64(&rb_fresh);
                return hr2;
            }
            if (hr2 == DXGI_ERROR_WAS_STILL_DRAWING && sh.valid) {   // GPU busy: hand out last finished result
                m->pData = sh.data.data(); m->RowPitch = size; m->DepthPitch = size;
                sh.mappedShadow = true;
                InterlockedIncrement64(&rb_shadow);
                return S_OK;
            }
            InterlockedIncrement64(&rb_block);          // nothing cached yet: wait once
        }
    }
    double t0 = Now(); HRESULT hr = o_Map(c, r, s, t, f, m); double ms = (Now() - t0) * 1000.0;
    if (g_rbFix && SUCCEEDED(hr) && r && m && t == D3D11_MAP_READ) {
        UINT size = SmallStagingReadBuffer(r);
        if (size) { LockG<SrwMutex> g(g_rbLock); Shadow& sh = (*g_rb)[r]; if (sh.size != size) { sh.size = size; sh.data.assign(size, 0); } memcpy(sh.data.data(), m->pData, size); sh.valid = true; sh.mappedShadow = false; }
    }
    InterlockedAdd64(&fr_mapUs, (LONG64)(ms * 1000.0));
    if (ms >= 2.0 && r && (g_slowMapLogged < 60 || (ms >= 15.0 && g_slowMapLogged < 400))) {
        g_slowMapLogged++;
        char desc[256]; DescribeResource(r, desc, sizeof desc);
        HMODULE mod = nullptr; GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCWSTR)ra, &mod);
        wchar_t mn[MAX_PATH] = L"?"; if (mod) { GetModuleFileNameW(mod, mn, MAX_PATH); }
        const wchar_t* base = wcsrchr(mn, L'\\'); base = base ? base + 1 : mn;
        Log("SLOWMAP %.1f ms type=%s flags=0x%x sub=%u res=%p %s | caller %ls+0x%llx hr=0x%08lx",
            ms, (t >= 1 && t <= 5) ? kMapType[t] : "?", f, s, (void*)r, desc, base, (unsigned long long)((BYTE*)ra - (BYTE*)mod), (unsigned long)hr);
    }
    return hr;
}
static void STDMETHODCALLTYPE h_UpdateSubresource(ID3D11DeviceContext* c, ID3D11Resource* r, UINT s, const D3D11_BOX* b, const void* p, UINT rp, UINT dp) {
    double t0 = Now(); o_UpdateSubresource(c, r, s, b, p, rp, dp);
    InterlockedIncrement64(&fr_upd); InterlockedAdd64(&fr_updUs, (LONG64)((Now() - t0) * 1e6));
}

static void OnFrame() {
    double now = Now();
    if (g_presentTid != GetCurrentThreadId()) {
        int before = GetThreadPriority(GetCurrentThread());
        if (g_renderPrio != -99) SetThreadPriority(GetCurrentThread(), g_renderPrio);
        Log("render thread %lu (priority %d -> %d)", GetCurrentThreadId(), before, GetThreadPriority(GetCurrentThread()));
    }
    g_presentTid = GetCurrentThreadId();
    InterlockedExchange64(&g_bgFrameUs, 0); InterlockedIncrement64(&g_frameNo);
    LONG64 ioB = InterlockedExchange64(&fr_ioBytes, 0), ioN = InterlockedExchange64(&fr_ioReads, 0), ioM = InterlockedExchange64(&fr_ioMain, 0), pace = InterlockedExchange64(&fr_paceUs, 0);
    LONG64 tx = InterlockedExchange64(&fr_tex, 0), txB = InterlockedExchange64(&fr_texBytes, 0), txUs = InterlockedExchange64(&fr_texUs, 0), txMax = InterlockedExchange64(&fr_texMaxUs, 0);
    LONG64 bf = InterlockedExchange64(&fr_buf, 0), bfUs = InterlockedExchange64(&fr_bufUs, 0), sh = InterlockedExchange64(&fr_sh, 0), shUs = InterlockedExchange64(&fr_shUs, 0);
    LONG64 up = InterlockedExchange64(&fr_upd, 0), upUs = InterlockedExchange64(&fr_updUs, 0), mpUs = InterlockedExchange64(&fr_mapUs, 0);
    LONG64 txBg = InterlockedExchange64(&fr_texBg, 0), txBgUs = InterlockedExchange64(&fr_texBgUs, 0), shBg = InterlockedExchange64(&fr_shBg, 0), shBgUs = InterlockedExchange64(&fr_shBgUs, 0);
    if (g_lastPresent == 0) { g_lastPresent = now; g_winStart = now; return; }
    double dt = (now - g_lastPresent) * 1000.0; g_lastPresent = now;
    g_frames++; g_winFrames++; g_winDt.push_back((float)dt);
    if (dt > g_worst) g_worst = dt;
    if (g_avgDt == 0) g_avgDt = dt;
    bool hitch = g_frames > 120 && dt > g_avgDt * 1.5 && dt > g_avgDt + g_hitchMs && dt < 5000.0;
    if (!hitch) g_avgDt += (dt - g_avgDt) * 0.05;
    else {
        g_hitches++; g_winHitch++;
        double excess = dt - g_avgDt;
        double parts[5] = { ioM ? excess : 0.0, (txUs + bfUs) / 1000.0, shUs / 1000.0, (upUs + mpUs) / 1000.0, g_presentDur };
        int best = 5; double bv = excess * 0.30;
        for (int i = 0; i < 5; i++) if (parts[i] > bv) { bv = parts[i]; best = i; }
        if (best == 5 && (shBgUs + txBgUs) / 1000.0 > excess * 0.5) best = 6;
        g_cause[best]++;
        if (g_frameLog && g_hitchLogged < 40) {
            g_hitchLogged++;
            Log("HITCH %.1f ms (avg %.1f) -> %s | game-thread: tex %lld (%.1f ms, max %.1f, %.1f Mpx) buf %lld (%.1f ms) shaders %lld (%.1f ms) update %lld (%.1f ms) map %.1f ms prevPresent %.1f ms | bg-thread: tex %lld (%.1f ms) shaders %lld (%.1f ms) | IO %lld reads %.1f MB (game-thread %lld) pacing %.1f ms",
                dt, g_avgDt, kCause[best], tx, txUs / 1000.0, txMax / 1000.0, txB / 1e6, bf, bfUs / 1000.0, sh, shUs / 1000.0, up, upUs / 1000.0, mpUs / 1000.0, g_presentDur,
                txBg, txBgUs / 1000.0, shBg, shBgUs / 1000.0, ioN, ioB / 1048576.0, ioM, pace / 1000.0);
        }
    }
    if (now - g_winStart >= 10.0) {
        double w = now - g_winStart;
        Log("FRAME last %.0fs: %.1f fps avg, worst %.1f ms, %ld spikes | causes so far: io-game %ld, tex/buf %ld, shader %ld, map/update %ld, present %ld, loader %ld, unknown %ld",
            w, g_winFrames / w, g_worst, g_winHitch, g_cause[0], g_cause[1], g_cause[2], g_cause[3], g_cause[4], g_cause[6], g_cause[5]);
        if (g_shaderCache) Log("SHADERS last %.0fs: %lld new (recorded), %lld already cached, %lld were pre-created, %lld handed back ready (no driver work)", w, InterlockedExchange64(&sc_new, 0), InterlockedExchange64(&sc_hits, 0), InterlockedExchange64(&sc_pre, 0), InterlockedExchange64(&sc_reused, 0));
        if (g_bgBudgetMs > 0) { LONG64 w_ = InterlockedExchange64(&bt_waits, 0); Log("LOADER last %.0fs: budget %.1f ms/frame + %.0f ms render idle time, loader waited %lld times (%.1f ms total, %lld hit the %.0f ms limit)", w, g_bgBudgetMs, InterlockedExchange64(&bt_idleUs, 0) / 1000.0, w_, InterlockedExchange64(&bt_waitUs, 0) / 1000.0, InterlockedExchange64(&bt_timeouts, 0), g_bgMaxWaitMs); }
        if (g_rbFix) Log("READBACK last %.0fs: fresh %lld, last-finished (no wait) %lld, blocking %lld, harvested %lld", w,
            InterlockedExchange64(&rb_fresh, 0), InterlockedExchange64(&rb_shadow, 0), InterlockedExchange64(&rb_block, 0), InterlockedExchange64(&rb_harvest, 0));
        if (!g_winDt.empty()) {
            std::vector<float> v = g_winDt; std::sort(v.begin(), v.end());
            auto pct = [&](double q) { return v[(size_t)((v.size() - 1) * q)]; };
            double mean = 0; for (float x : v) mean += x; mean /= v.size();
            double var = 0; for (float x : v) var += (x - mean) * (x - mean); var /= v.size();
            Log("FRAMETIME last %.0fs: avg %.2f ms, p50 %.2f, p99 %.2f, p99.9 %.2f, stddev %.2f ms (FPSLimit %.0f)", w, mean, pct(0.5), pct(0.99), pct(0.999), sqrt(var), g_fpsLimit);
            g_winDt.clear();
        }
        g_winStart = now; g_winFrames = 0; g_winHitch = 0; g_worst = 0; g_hitchLogged = 0;
    }
}
static double g_nextFrame = 0;
static thread_local HANDLE t_fpsTimer = nullptr;
static void LimitFps() {
    if (g_fpsLimit <= 0) return;
    double period = 1.0 / g_fpsLimit, now = Now();
    if (g_nextFrame == 0 || now - g_nextFrame > period * 2) g_nextFrame = now;   // reset after a hitch
    double wait = g_nextFrame - now;
    struct IdleGuard { double t; IdleGuard() : t(Now()) { g_renderIdle = 1; } ~IdleGuard() { g_renderIdle = 0; InterlockedAdd64(&bt_idleUs, (LONG64)((Now() - t) * 1e6)); } };
    IdleGuard idle_; (void)wait;
    if (wait > 0.0015) {                                     // sleep most of it, spin the last ~1 ms
        if (!t_fpsTimer) t_fpsTimer = CreateWaitableTimerExW(nullptr, nullptr, 0x00000002, TIMER_ALL_ACCESS);
        LARGE_INTEGER due; due.QuadPart = -(LONGLONG)((wait - 0.001) * 1e7);
        if (t_fpsTimer && SetWaitableTimer(t_fpsTimer, &due, 0, nullptr, nullptr, FALSE)) WaitForSingleObject(t_fpsTimer, INFINITE); else Sleep((DWORD)((wait - 0.001) * 1000));
    }
    while (Now() < g_nextFrame) YieldProcessor();
    g_nextFrame += period;
}
#include "wide.inc"
static HRESULT STDMETHODCALLTYPE h_Present(IDXGISwapChain* sc, UINT si, UINT fl) {
    if (t_inPresent) return g_realPresent(sc, si, fl);   // another hook chained back to us
    struct G { G() { t_inPresent++; } ~G() { t_inPresent--; } } g;
    InterlockedIncrement64(&g_presentCalls); ApplyPostFxOverrides(); if (!(fl & DXGI_PRESENT_TEST)) WideBars(sc); LimitFps(); OnFrame(); double t0 = Now(); HRESULT r = o_Present(sc, si, fl); g_presentDur = (Now() - t0) * 1000.0; return r;
}
static HRESULT STDMETHODCALLTYPE h_Present1(IDXGISwapChain1* sc, UINT si, UINT fl, const DXGI_PRESENT_PARAMETERS* p) {
    if (t_inPresent) return g_realPresent1(sc, si, fl, p);
    struct G { G() { t_inPresent++; } ~G() { t_inPresent--; } } g;
    InterlockedIncrement64(&g_presentCalls); ApplyPostFxOverrides(); if (!(fl & DXGI_PRESENT_TEST)) WideBars(sc); LimitFps(); OnFrame(); double t0 = Now(); HRESULT r = o_Present1(sc, si, fl, p); g_presentDur = (Now() - t0) * 1000.0; return r;
}
// Present/Present1 are hooked by patching the swap chain's vtable slot (not the function body).
// On native DXGI, overlays (Steam, NVIDIA, Discord, RTSS...) patch the body of Present after us and
// could knock an inline hook out; the vtable is what the game itself calls, so we always run first.
static void** g_scVtbl = nullptr; static void** g_sc1Vtbl = nullptr;
static bool PatchSlot(void** vt, int slot, void* det, void** orig) {
    if (!vt || vt[slot] == det) return false;
    DWORD op; if (!VirtualProtect(&vt[slot], sizeof(void*), PAGE_EXECUTE_READWRITE, &op)) return false;
    *orig = vt[slot]; vt[slot] = det; VirtualProtect(&vt[slot], sizeof(void*), op, &op); FlushInstructionCache(GetCurrentProcess(), &vt[slot], sizeof(void*));
    return true;
}
static void CheckPresentHooks(bool log) {
    if (g_scVtbl && g_scVtbl[8] != (void*)h_Present && PatchSlot(g_scVtbl, 8, (void*)h_Present, (void**)&o_Present) && log) Log("SwapChain::Present vtable slot was replaced by someone else, re-hooked");
    if (g_sc1Vtbl && g_sc1Vtbl[22] != (void*)h_Present1 && PatchSlot(g_sc1Vtbl, 22, (void*)h_Present1, (void**)&o_Present1) && log) Log("SwapChain::Present1 vtable slot was replaced by someone else, re-hooked");
}
static void HookSwapChain(IDXGISwapChain* sc) {
    if (!sc) return;
    void** vt = *(void***)sc;
    if (!g_scVtbl || vt != g_scVtbl) {
        if (g_scVtbl && vt != g_scVtbl) Log("new swap chain with a different vtable, hooking it too");
        g_scVtbl = vt; bool ok = PatchSlot(vt, 8, (void*)h_Present, (void**)&o_Present);
        if (ok && !g_realPresent) g_realPresent = o_Present;
        Log("hook SwapChain::Present    (vtable) %s", ok || vt[8] == (void*)h_Present ? "OK" : "FAILED");
    }
    IDXGISwapChain1* sc1 = nullptr;
    if (SUCCEEDED(sc->QueryInterface(__uuidof(IDXGISwapChain1), (void**)&sc1)) && sc1) {
        void** vt1 = *(void***)sc1;
        if (vt1 != g_sc1Vtbl) { g_sc1Vtbl = vt1; bool ok = PatchSlot(vt1, 22, (void*)h_Present1, (void**)&o_Present1); if (ok && !g_realPresent1) g_realPresent1 = o_Present1; Log("hook SwapChain::Present1   (vtable) %s", ok || vt1[22] == (void*)h_Present1 ? "OK" : "FAILED"); }
        sc1->Release();
    }
}
static HRESULT STDMETHODCALLTYPE h_CreateSwapChain(IDXGIFactory* f, IUnknown* dev, DXGI_SWAP_CHAIN_DESC* d, IDXGISwapChain** out) {
    HRESULT r = o_CreateSwapChain(f, dev, d, out); if (SUCCEEDED(r) && out) HookSwapChain(*out); return r;
}
static HRESULT STDMETHODCALLTYPE h_CreateSwapChainForHwnd(IDXGIFactory2* f, IUnknown* dev, HWND w, const DXGI_SWAP_CHAIN_DESC1* d, const DXGI_SWAP_CHAIN_FULLSCREEN_DESC* fd, IDXGIOutput* o, IDXGISwapChain1** out) {
    HRESULT r = o_CreateSwapChainForHwnd(f, dev, w, d, fd, o, out); if (SUCCEEDED(r) && out) HookSwapChain(*out); return r;
}
static HRESULT WINAPI h_CreateDXGIFactory1(REFIID riid, void** pp) {
    WideInstall("CreateDXGIFactory1");
    HRESULT r = o_CreateDXGIFactory1(riid, pp);
    if (SUCCEEDED(r) && pp && *pp) {
        IUnknown* u = (IUnknown*)*pp; IDXGIFactory* f = nullptr;
        if (SUCCEEDED(u->QueryInterface(__uuidof(IDXGIFactory), (void**)&f)) && f) {
            HookV(f, 10, (LPVOID)h_CreateSwapChain, (LPVOID*)&o_CreateSwapChain, "Factory::CreateSwapChain");
            IDXGIFactory2* f2 = nullptr;
            if (SUCCEEDED(f->QueryInterface(__uuidof(IDXGIFactory2), (void**)&f2)) && f2) { HookV(f2, 15, (LPVOID)h_CreateSwapChainForHwnd, (LPVOID*)&o_CreateSwapChainForHwnd, "Factory::CreateSwapChainForHwnd"); f2->Release(); }
            f->Release();
        }
    }
    return r;
}
static HRESULT WINAPI h_D3D11CreateDevice(IDXGIAdapter* a, D3D_DRIVER_TYPE dt, HMODULE sw, UINT fl, const D3D_FEATURE_LEVEL* fls, UINT nfl, UINT sdk, ID3D11Device** dev, D3D_FEATURE_LEVEL* ofl, ID3D11DeviceContext** ctx) {
    WideInstall("D3D11CreateDevice");
    UINT fl0 = fl;
    // Native D3D11: a SINGLETHREADED device must not be touched from other threads. The shader
    // precache creates shaders on a background thread, so make the device thread-safe (DXVK always is).
    if (g_shaderCache && (fl & D3D11_CREATE_DEVICE_SINGLETHREADED)) fl &= ~D3D11_CREATE_DEVICE_SINGLETHREADED;
    HRESULT r = o_D3D11CreateDevice(a, dt, sw, fl, fls, nfl, sdk, dev, ofl, ctx);
    if (FAILED(r) && fl != fl0) r = o_D3D11CreateDevice(a, dt, sw, fl = fl0, fls, nfl, sdk, dev, ofl, ctx);
    {
        char mod[MAX_PATH] = "?"; HMODULE hm = nullptr;
        if (GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT, (LPCSTR)o_D3D11CreateDevice, &hm)) GetModuleFileNameA(hm, mod, MAX_PATH);
        Log("D3D11CreateDevice: hr=0x%08lx flags=0x%x (game asked 0x%x) driverType=%d runtime=%s", (unsigned long)r, fl, fl0, (int)dt, mod);
    }
    if (SUCCEEDED(r) && dev && *dev && (fl & D3D11_CREATE_DEVICE_SINGLETHREADED) && g_shaderCache) {
        g_shaderCache = 0; Log("shader cache: device is single-threaded, precache disabled for safety");
    }
    if (SUCCEEDED(r) && dev && *dev) {
        ID3D11Device* d = *dev;
        HookV(d, 3, (LPVOID)h_CreateBuffer, (LPVOID*)&o_CreateBuffer, "Device::CreateBuffer");
        HookV(d, 5, (LPVOID)h_CreateTexture2D, (LPVOID*)&o_CreateTexture2D, "Device::CreateTexture2D");
        HookV(d, 6, (LPVOID)h_CreateTexture3D, (LPVOID*)&o_CreateTexture3D, "Device::CreateTexture3D");
        HookV(d, 12, (LPVOID)h_CreateVS, (LPVOID*)&o_CreateVS, "Device::CreateVertexShader");
        HookV(d, 13, (LPVOID)h_CreateGS, (LPVOID*)&o_CreateGS, "Device::CreateGeometryShader");
        HookV(d, 15, (LPVOID)h_CreatePS, (LPVOID*)&o_CreatePS, "Device::CreatePixelShader");
        HookV(d, 18, (LPVOID)h_CreateCS, (LPVOID*)&o_CreateCS, "Device::CreateComputeShader");
        HookV(d, 16, (LPVOID)h_CreateHS, (LPVOID*)&o_CreateHS, "Device::CreateHullShader");
        HookV(d, 17, (LPVOID)h_CreateDS, (LPVOID*)&o_CreateDS, "Device::CreateDomainShader");
        if (g_shaderCache && !g_scDevice) {
            g_scDevice = d; d->AddRef();
            // index what is already recorded, then append new shaders to the same file
            wchar_t path[MAX_PATH]; swprintf(path, MAX_PATH, L"%lsSunsetShaderCache.bin", g_dir);
            if (FILE* f = _wfopen(path, L"rb")) {
                std::vector<BYTE> buf; BYTE type; DWORD len;
                while (fread(&type, 1, 1, f) == 1 && fread(&len, 4, 1, f) == 1 && len && len <= 4 * 1024 * 1024) {
                    buf.resize(len); if (fread(buf.data(), 1, len, f) != len) break;
                    g_scKnown->insert(Fnv(buf.data(), len, type));
                }
                fclose(f);
            }
            g_scFile = _wfopen(path, L"ab");
            Log("shader cache: %zu shaders on disk", g_scKnown->size());
            CloseHandle(CreateThread(nullptr, 0, PrecacheThread, nullptr, 0, nullptr));
        }
        ID3D11DeviceContext* c = nullptr; d->GetImmediateContext(&c);
        if (c) {
            HookV(c, 14, (LPVOID)h_Map, (LPVOID*)&o_Map, "Context::Map");
            HookV(c, 15, (LPVOID)h_Unmap, (LPVOID*)&o_Unmap, "Context::Unmap");
            HookV(c, 46, (LPVOID)h_CopySubresourceRegion, (LPVOID*)&o_CopySubresourceRegion, "Context::CopySubresourceRegion");
            HookV(c, 47, (LPVOID)h_CopyResource, (LPVOID*)&o_CopyResource, "Context::CopyResource");
            HookV(c, 49, (LPVOID)h_CopyStructureCount, (LPVOID*)&o_CopyStructureCount, "Context::CopyStructureCount");
            HookV(c, 48, (LPVOID)h_UpdateSubresource, (LPVOID*)&o_UpdateSubresource, "Context::UpdateSubresource");
            c->Release();
        }
    }
    return r;
}
// Find what the exe's import table actually points at (DXVK, ReShade, ...).
static void* ExeImport(const char* dll, const char* fn) {
    BYTE* base = (BYTE*)GetModuleHandleW(nullptr);
    auto nt = (IMAGE_NT_HEADERS*)(base + ((IMAGE_DOS_HEADER*)base)->e_lfanew);
    auto& dir = nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
    if (!dir.VirtualAddress) return nullptr;
    for (auto imp = (IMAGE_IMPORT_DESCRIPTOR*)(base + dir.VirtualAddress); imp->Name; imp++) {
        if (_stricmp((char*)(base + imp->Name), dll)) continue;
        auto names = (IMAGE_THUNK_DATA*)(base + (imp->OriginalFirstThunk ? imp->OriginalFirstThunk : imp->FirstThunk));
        auto iat = (IMAGE_THUNK_DATA*)(base + imp->FirstThunk);
        for (; names->u1.AddressOfData; names++, iat++) {
            if (IMAGE_SNAP_BY_ORDINAL(names->u1.Ordinal)) continue;
            auto ibn = (IMAGE_IMPORT_BY_NAME*)(base + names->u1.AddressOfData);
            if (!strcmp((char*)ibn->Name, fn)) return (void*)iat->u1.Function;
        }
    }
    return nullptr;
}
static void InstallGfx() {
    if (!g_frameLog && !g_wide) return;
    void* f = ExeImport("dxgi.dll", "CreateDXGIFactory1");
    if (!f) f = (void*)GetProcAddress(GetModuleHandleW(L"dxgi"), "CreateDXGIFactory1");
    void* d = ExeImport("d3d11.dll", "D3D11CreateDevice");
    if (!d) d = (void*)GetProcAddress(GetModuleHandleW(L"d3d11"), "D3D11CreateDevice");
    MH_STATUS s1 = f ? MH_CreateHook(f, (LPVOID)h_CreateDXGIFactory1, (LPVOID*)&o_CreateDXGIFactory1) : MH_ERROR_FUNCTION_NOT_FOUND;
    if (s1 == MH_OK) s1 = MH_EnableHook(f);
    MH_STATUS s2 = d ? MH_CreateHook(d, (LPVOID)h_D3D11CreateDevice, (LPVOID*)&o_D3D11CreateDevice) : MH_ERROR_FUNCTION_NOT_FOUND;
    if (s2 == MH_OK) s2 = MH_EnableHook(d);
    Log("hook CreateDXGIFactory1 at %p: %s", f, MH_StatusToString(s1));
    Log("hook D3D11CreateDevice  at %p: %s", d, MH_StatusToString(s2));
}
// If the game keeps rendering (Map calls) but our Present hook stops being called, someone replaced
// the vtable slot: put ours back (chaining to theirs) and log it.
static void PresentWatchdog() {
    static double lastCheck = 0; static LONG64 lastCalls = 0; static int lost = 0;
    double now = Now(); if (now - lastCheck < 2.0) return; lastCheck = now;
    LONG64 calls = g_presentCalls;
    if (calls == lastCalls && (g_scVtbl || g_sc1Vtbl)) { if (lost++ < 20) { Log("Present hook not called for 2 s, checking swap chain hooks"); CheckPresentHooks(true); } }
    lastCalls = calls;
}
