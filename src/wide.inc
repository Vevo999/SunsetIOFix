// Ultrawide support (any aspect wider than 16:9):
//  - the game pillarboxes itself to 16:9; the three places that use "height * 16/9" get the real aspect instead
//  - gameplay/cinematic cameras become Hor+ (same vertical view as 16:9, more at the sides)
//  - real-time cutscenes fill the screen (CutsceneBars=0) or are framed in 16:9 (1); prerecorded movies are always 16:9 with bars
// Everything is verified byte by byte first; if the executable is a different version nothing is touched.
#include <d3d11.h>
#include <vector>
#include <string.h>
#ifndef WIDE_BASE
#define WIDE_BASE ((BYTE*)GetModuleHandleW(nullptr))
#endif
static int g_wide = 1;          // Ultrawide
static int g_wideFov = 1;       // AdaptiveFOV
static int g_wideBars = 0;      // CutsceneBars, real-time cutscenes only
static int g_wideHud = 1;       // HudWide
static int g_wideMenu = 1;      // MenuWide
static double g_hudSpread = 100; // HudSpread, percent of the way from the 16:9 picture to the screen edges
static volatile LONG g_wideState = 0;      // 0 = not installed yet, 1 = installed, -1 = failed
struct WideCells { float aspect9; int movieW; };   // aspect9 = 9 * width / height, replaces the 16.0 constant
static volatile WideCells* g_cells = nullptr;
static volatile LONG g_movieFrame = 0;     // a fullscreen movie was drawn since the last Present

static const float kAspect169 = 16.0f / 9.0f;
static const DWORD RVA_RESCHANGE = 0x17e3260, RVA_SCREENINIT = 0x1890f90, RVA_SETPERSP = 0x1895fd0, RVA_DRAWMOVIE = 0x18927f0;
static const DWORD RVA_DESIRED_W = 0x42aed7c, RVA_DESIRED_H = 0x42aed80, RVA_VIEW_W = 0x42aeeb0, RVA_VIEW_H = 0x42aeeb4, RVA_CAMLAYER = 0x351e984;

static const DWORD RVA_GUIUPDATE = 0x194ac90, RVA_POIUPDATE = 0x12a0760, RVA_GUIINVOKE = 0x1954400, RVA_GETVAR = 0x20d8bc0, RVA_SETVAR = 0x20dfc90;
static const DWORD RVA_MOVIE = 0x4338ca8, RVA_HUDTABLE = 0x420f1c8;

typedef UINT_PTR (*Pass4_t)(void*, void*, void*, void*);
typedef void (*SetPersp_t)(void*, void*, float, float, float, float, float, float, float, float, UINT_PTR);
typedef void (*DrawMovie_t)(BYTE*, int);
static Pass4_t o_ResChange, o_ScreenInit; static SetPersp_t o_SetPersp; static DrawMovie_t o_DrawMovie;

static int  WideInt(DWORD rva) { return *(volatile int*)(WIDE_BASE + rva); }
static bool InCutscene() { return WideInt(RVA_CAMLAYER) == 1; }   // camera layers: 0 vanity, 1 cinematic, 2 gameplay, 3 frontend

static void UpdateAspect(const char* why) {
    int w = WideInt(RVA_DESIRED_W), h = WideInt(RVA_DESIRED_H);
    // the tiny extra keeps the game's float->int truncation from losing one pixel of width
    float n = (w > 0 && h > 0 && (double)w * 9 > (double)h * 16) ? (float)(9.0 * w / h * (1.0 + 2e-6)) : 16.0f;
    if (g_cells->aspect9 != n) Log("ultrawide: %s %dx%d, aspect %.3f (%s)", why, w, h, h > 0 ? (double)w / h : 0.0, n > 16.0f ? "wider than 16:9, full width enabled" : "16:9 or narrower, game unchanged");
    g_cells->aspect9 = n;
}
static UINT_PTR h_ResChange(void* a, void* b, void* c, void* d) {
    UpdateAspect("resolution change"); UINT_PTR r = o_ResChange(a, b, c, d);
    Log("ultrawide: game viewport is now %dx%d", WideInt(RVA_VIEW_W), WideInt(RVA_VIEW_H)); return r;
}
static UINT_PTR h_ScreenInit(void* a, void* b, void* c, void* d) {
    UpdateAspect("start"); UINT_PTR r = o_ScreenInit(a, b, c, d);
    Log("ultrawide: game viewport is %dx%d", WideInt(RVA_VIEW_W), WideInt(RVA_VIEW_H)); return r;
}
// fov is the full horizontal angle and the game derives the vertical one from it, so a wide screen would crop top and bottom.
static float HorPlus(float fov, float aspect) { return 2.0f * atanf(tanf(fov * 0.5f) * aspect / kAspect169); }
static void h_SetPersp(void* view, void* mtx, float zn, float zf, float fov, float aspect, float a, float b, float c, float d, UINT_PTR e) {
    DWORD_PTR ret = (BYTE*)__builtin_return_address(0) - WIDE_BASE;
    // only the player/cinematic cameras; shadow, reflection and offscreen views use other callers
    if (aspect > kAspect169 * 1.002f && fov > 0.01f && fov < 3.0f && (ret == 0x19b509e || ret == 0x19ab5e8 || ret == 0x199b390) &&
        (g_wideFov || InCutscene())) {
        float f = HorPlus(fov, aspect);
        static volatile LONG once = 0;
        if (!InterlockedExchange(&once, 1)) Log("ultrawide: adaptive FOV active, horizontal %.1f -> %.1f degrees (aspect %.3f)", fov * 57.29578f, f * 57.29578f, aspect);
        fov = f;
    }
    o_SetPersp(view, mtx, zn, zf, fov, aspect, a, b, c, d, e);
}
// Fullscreen movies are stretched over the whole viewport: draw them 16:9 and centred.
static void h_DrawMovie(BYTE* items, int count) {
    int vw = WideInt(RVA_VIEW_W), vh = WideInt(RVA_VIEW_H), mw = (int)(vh * 16LL / 9);
    if (mw >= vw || count <= 0 || count > 16) { g_cells->movieW = vw; o_DrawMovie(items, count); return; }
    float saved[16], shift = (float)((vw - mw) / 2);
    g_cells->movieW = mw;
    for (int i = 0; i < count; i++) { float* it = *(float**)(items + 8 + i * 16); saved[i] = it[0]; it[0] = shift; }
    o_DrawMovie(items, count);
    for (int i = 0; i < count; i++) (*(float**)(items + 8 + i * 16))[0] = saved[i];
    InterlockedExchange(&g_movieFrame, 1);
}

// ---- HUD. The interface is one Scaleform movie with a 1920x1080 stage, shown 16:9 in the middle of the screen.
// Each HUD panel is a display object with a known x, so panels are slid towards the real screen edges through the
// movie's own variables, without touching any game file. Menus and subtitles stay centred.
struct GfxValue { void* link[2]; void* iface; int type; int pad; double num; void* aux; };   // Scaleform::GFx::Value, 0x30 bytes
static_assert(sizeof(GfxValue) == 0x30, "GFx::Value layout");
typedef bool (*GetVar_t)(void*, GfxValue*, const char*);
typedef bool (*SetVar_t)(void*, const char*, const GfxValue*, int);
typedef bool (*GuiInvoke_t)(void*, const char*, GfxValue*, int, UINT_PTR, UINT_PTR, UINT_PTR, UINT_PTR);
static Pass4_t o_GuiUpdate, o_PoiUpdate; static GuiInvoke_t o_GuiInvoke;
static volatile float g_poiScale = 1.0f;   // screen width / 16:9 width, once the marker layer has been moved
struct HudItem { const char* path; double base; double side; double last; bool seen; };   // side: how many "margins" to move, + = right
static HudItem g_hudItems[] = {
    { "root1.playerHUD0.healthManager.x",                          0, -1 },
    { "root1.playerHUD0.ammoManager.x",                            0, -1 },
    { "root1.playerHUD0.overdriveManager.x",                       0, -1 },
    { "root1.playerHUD0.radarManager.x",                           0, -1 },
    { "root1.playerHUD0.objectivesManager.x",                      0, -1 },
    { "root1.playerHUD0.progressBarManager.x",                     0, -1 },
    { "root1.playerHUD0.scrapManager.x",                           0, -1 },
    { "root1.playerHUD0.scrapManager.scoreCounter.x",           1560, +2 },   // its parent moved left, it belongs on the right
    { "root1.playerHUD0.styleManager.x",                           0, +1 },
    { "root1.playerHUD0.messageManager.smallUpdatesMessage.x",   274, -1 },
    { "root1.playerHUD0.messageManager.helpQueue.x",            1370, +1 },
    { "root1.playerHUD0.messageManager.comboMessage.x",         1370, +1 },
    { "root1.playerHUD0.messageManager.awardsQueue.x",          1820, +1 },
    { "root1.playerHUD0.messageManager.message_phone.x",        1784, +1 },
    { "root1.playerHUD0.messageManager.rnq.x",                  1856, +1 },
    { "root1.playerHUD0.messageManager.connectQueue.x",         1840, +1 },
};
static bool GetNum(void* movie, const char* path, double* out) {
    GfxValue v{};
    bool ok = ((GetVar_t)(WIDE_BASE + RVA_GETVAR))(movie, &v, path);
    if (v.type & 0x40) { ((void (*)(void*, GfxValue*, double))(*(void***)v.iface)[2])(v.iface, &v, v.num); return false; }   // release a managed value
    if (!ok) return false;
    if (v.type == 5) *out = v.num; else if (v.type == 3) *out = *(int*)&v.num; else return false;
    return true;
}
static bool SetNum(void* movie, const char* path, double x) {
    GfxValue v{}; v.type = 5; v.num = x;
    return ((SetVar_t)(WIDE_BASE + RVA_SETVAR))(movie, path, &v, 0);
}
static double ScreenScale() {   // 1 on 16:9, 1.34 on 3440x1440, 2 on 32:9
    int w = WideInt(RVA_VIEW_W), h = WideInt(RVA_VIEW_H);
    double k = h > 0 ? (double)w / h / (16.0 / 9.0) : 1.0; return k > 1.002 ? k : 1.0;
}
// Pause menu and full-screen map. Their backgrounds are drawn 1920 wide, so on a wider screen the picture stops at 16:9.
// The backgrounds grow with the screen around its centre, and the map's side panels go to the screen edges.
struct MenuItem { const char* path; double base; enum { Zoom, Stretch, Left, Right } how; bool seen; };
static MenuItem g_menuItems[] = {
    { "bg",                                      0, MenuItem::Zoom },      // keeps its proportions
    { "overlay.header_bg",                     -26, MenuItem::Stretch },   // brush strokes along the top and the bottom
    { "overlay.footer_bg",                    -146, MenuItem::Stretch },
    { "map.paper_texture",                       0, MenuItem::Zoom },
    { "map.mission_info_panel",                  0, MenuItem::Left },
    { "map.button_hints_legend",               100, MenuItem::Left },
    { "map.inst_fast_travel_disabled_warning", 100, MenuItem::Left },
    { "map.legend_panel_animator",          1432.8, MenuItem::Right },
};
static const int MENU_PAPER = 3;
static bool MenuSet(void* movie, const char* item, const char* prop, double want, double tol) {
    char p[128]; snprintf(p, sizeof p, "root1.pauseShell.%s.%s", item, prop);
    double x; if (!GetNum(movie, p, &x)) return false;
    return fabs(x - want) <= tol || SetNum(movie, p, want);
}
// Object access through the value's own interface, the way the game's code does it (+0x10 release, +0x20 get, +0x28 set, +0x30 call).
static bool GfxIsObj(const GfxValue& v) { return (v.type & 0x8f) == 10; }   // a display object
static void* GfxData(const GfxValue& v) { void* p; memcpy(&p, &v.num, sizeof p); return p; }
static void GfxFree(GfxValue& v) { if (v.type & 0x40) ((void (*)(void*, GfxValue*, void*))(*(void***)v.iface)[2])(v.iface, &v, GfxData(v)); v.type = 0; }
static bool ObjGet(const GfxValue& o, const char* name, double* out) {
    GfxValue r{}; bool ok = ((bool (*)(void*, void*, const char*, GfxValue*, bool))(*(void***)o.iface)[4])(o.iface, GfxData(o), name, &r, true);
    if (ok && r.type == 5) *out = r.num; else if (ok && r.type == 3) *out = *(int*)&r.num; else ok = false;
    GfxFree(r); return ok;
}
static bool ObjSet(const GfxValue& o, const char* name, double x) {
    GfxValue v{}; v.type = 5; v.num = x;
    return ((bool (*)(void*, void*, const char*, const GfxValue*, bool))(*(void***)o.iface)[5])(o.iface, GfxData(o), name, &v, true);
}
// The map's paper is multiplied over a blue 1920x1080 rectangle. That rectangle has no name, so it is reached as a child of the map screen.
static bool MapSea(void* movie, double k) {
    GfxValue map{}; bool done = false;
    if (((GetVar_t)(WIDE_BASE + RVA_GETVAR))(movie, &map, "root1.pauseShell.map") && GfxIsObj(map))
        for (int n = 0; n < 3 && !done; n++) {   // it is the bottom one, below the named children
            GfxValue arg{}, c{}; arg.type = 5; arg.num = n; double w, h, sx, sy;
            bool ok = ((bool (*)(void*, void*, GfxValue*, const char*, const GfxValue*, size_t, bool))(*(void***)map.iface)[6])(map.iface, GfxData(map), &c, "getChildAt", &arg, 1, true);
            if (ok && GfxIsObj(c) && ObjGet(c, "width", &w) && ObjGet(c, "height", &h) && ObjGet(c, "scaleX", &sx) && ObjGet(c, "scaleY", &sy) &&
                fabs(w - 1920 * sx) < 4 && fabs(h - 1080 * sy) < 4)
                done = ObjSet(c, "x", -960.0 * (k - 1.0)) && ObjSet(c, "y", -540.0 * (k - 1.0)) && ObjSet(c, "scaleX", k) && ObjSet(c, "scaleY", k);
            GfxFree(c);
        }
    GfxFree(map); return done;
}
// Fades to black or white (cutscenes, loading) are a 1920x1080 rectangle too; without this the sides stay visible during a fade.
static void FadeLayout(void* movie) {
    static bool told = false; double x, k = ScreenScale();
    if (!GetNum(movie, "root1.overlay.overlay_mc.scaleX", &x) || fabs(x - k) < 0.001) return;
    bool ok = SetNum(movie, "root1.overlay.overlay_mc.x", -960.0 * (k - 1.0)) && SetNum(movie, "root1.overlay.overlay_mc.y", -540.0 * (k - 1.0)) &&
              SetNum(movie, "root1.overlay.overlay_mc.scaleX", k) && SetNum(movie, "root1.overlay.overlay_mc.scaleY", k);
    if (!told) { told = true; Log("ultrawide: screen fades cover the wide screen: %s", ok ? "OK" : "FAILED"); }
}
static bool MenuLayout(void* movie) {   // true while the pause menu is open
    static double lastK = 1.0; static int sea = 0;   // sea: 0 to do, 1 done, below 0 = failed tries
    double x, k = ScreenScale(), margin = 960.0 * (k - 1.0);
    if (!GetNum(movie, "root1.pauseShell.x", &x)) { for (auto& i : g_menuItems) i.seen = false; lastK = 1.0; return false; }
    if (k == 1.0 && lastK == 1.0) return true;   // 16:9: nothing to change, nothing to undo
    lastK = k;
    if (!GetNum(movie, "root1.pauseShell.map.paper_texture.scaleX", &x) || fabs(x - k) > 0.001) sea = 0;   // map closed, just opened, or new screen size
    for (auto& i : g_menuItems) {
        bool ok;
        if (i.how == MenuItem::Left) ok = MenuSet(movie, i.path, "x", i.base - margin, 0.1);
        else if (i.how == MenuItem::Right) ok = MenuSet(movie, i.path, "x", i.base + margin, 0.1);
        else {
            ok = MenuSet(movie, i.path, "x", i.base * k - margin, 0.1) && MenuSet(movie, i.path, "scaleX", k, 0.001);
            if (ok && i.how == MenuItem::Zoom) ok = MenuSet(movie, i.path, "y", -540.0 * (k - 1.0), 0.1) && MenuSet(movie, i.path, "scaleY", k, 0.001);
        }
        if (ok != i.seen) { i.seen = ok; if (ok) Log("ultrawide: menu %s now covers the wide screen", i.path); }
    }
    if (g_menuItems[MENU_PAPER].seen && sea <= 0 && sea > -60) {
        if (MapSea(movie, k)) { sea = 1; Log("ultrawide: map sea now covers the wide screen"); }
        else if (--sea == -60) Log("ultrawide: map sea not found, it stays 16:9");
    }
    // the invisible area that lets the mouse drag the map; the game puts it back to 16:9 each time the map moves
    double mx, ms;
    if (GetNum(movie, "root1.pauseShell.map.map.x", &mx) && GetNum(movie, "root1.pauseShell.map.map.scaleX", &ms) && ms > 0.01) {
        MenuSet(movie, "map.map.hitbox_mouse_map", "x", -(mx + margin) / ms, 0.5);
        MenuSet(movie, "map.map.hitbox_mouse_map", "scaleX", 1.92 * k / ms, 0.005);
    }
    return true;
}
static void HudLayout() {
    static unsigned tick = 0; static void* lastMovie = nullptr; static int moved = 0;
    static bool menuOpen = false;
    bool due = tick++ % 8 == 0; if (!due && !menuOpen) return;   // every update while the menu is open, so it never shows half done
    void* movie = *(void**)(WIDE_BASE + RVA_MOVIE); if (!movie) { g_poiScale = 1.0f; menuOpen = false; return; }
    void** vt = *(void***)movie;
    if (movie != lastMovie) {
        lastMovie = movie; g_poiScale = 1.0f; moved = 0; for (auto& i : g_hudItems) { i.last = 0; i.seen = false; }
        int mode = ((int (*)(void*))vt[15])(movie);
        Log("ultrawide: interface movie found, scale mode %d (1 = keeps proportions)", mode);
        if (mode != 1 && ScreenScale() > 1.0) { ((void (*)(void*, int))vt[14])(movie, 1); Log("ultrawide: interface switched to keep proportions"); }
    }
    if (due) FadeLayout(movie);
    if (g_wideMenu) menuOpen = MenuLayout(movie);
    if (!g_wideHud || !due) return;
    double x, k = ScreenScale(), margin = 1920.0 * (k - 1.0) / 2.0;
    // world markers: the game computes their position over the whole screen, so their layer covers the whole screen
    if (!GetNum(movie, "root1.playerHUD0.POIs.x", &x)) { g_poiScale = 1.0f; return; }
    if (fabs(x + margin) > 0.1) { if (!SetNum(movie, "root1.playerHUD0.POIs.x", -margin)) { g_poiScale = 1.0f; return; } }
    if (g_poiScale != (float)k) { g_poiScale = (float)k; Log("ultrawide: HUD margin %.0f, marker area %.0f wide, HudSpread %.0f%%", margin, 1920 * k, g_hudSpread); }
    double d = margin * g_hudSpread / 100.0;
    for (auto& i : g_hudItems) {
        if (!GetNum(movie, i.path, &x)) continue;
        double want = i.base + i.side * d;
        // only move a panel that is where the game (or this code) left it; anything else is an animation in progress
        if (fabs(x - want) > 0.1 && (fabs(x - i.base) < 0.6 || fabs(x - (i.base + i.last)) < 0.6)) { SetNum(movie, i.path, want); i.last = i.side * d; moved++; }
        if (!i.seen) { i.seen = true; Log("ultrawide: HUD %s %.0f -> %.0f", i.path + 17, x, want); }
    }
}
static UINT_PTR h_GuiUpdate(void* a, void* b, void* c, void* d) { HudLayout(); return o_GuiUpdate(a, b, c, d); }
static UINT_PTR h_PoiUpdate(void* self, void* poi, void* idx, void* d) {
    unsigned i = (unsigned)(UINT_PTR)idx;
    if (i <= 1) if (BYTE* hud = *(BYTE**)(WIDE_BASE + RVA_HUDTABLE + i * 8)) *(float*)(hud + 0xbc) = 1920.0f * g_poiScale;
    return o_PoiUpdate(self, poi, idx, d);
}
static bool h_GuiInvoke(void* self, const char* fn, GfxValue* args, int n, UINT_PTR e, UINT_PTR f, UINT_PTR g, UINT_PTR h) {
    // the auto-aim reticle is placed at a fraction of the 1920 stage; convert from a fraction of the whole screen
    if (g_poiScale > 1.0f && n == 4 && args && fn && fn[0] == 'S' && !strcmp(fn, "SetAutoHitReticle") && args[2].type == 5)
        args[2].num = (args[2].num - 0.5) * g_poiScale + 0.5;
    return o_GuiInvoke(self, fn, args, n, e, f, g, h);
}

struct WideSig { DWORD rva; int n; BYTE b[16]; const char* name; };
static const WideSig kWideSigs[] = {
    { 0x17e3260, 16, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x74,0x24,0x10,0x57,0x48,0x83,0xec,0x20,0x48}, "resolution change" },
    { 0x1890f90, 16, {0x48,0x89,0x5c,0x24,0x10,0x57,0x48,0x83,0xec,0x60,0x48,0x8b,0xd9,0x48,0x8b,0xfa}, "screen init" },
    { 0x1895fd0, 13, {0x48,0x89,0x5c,0x24,0x08,0x57,0x48,0x81,0xec,0x90,0x00,0x00,0x00}, "perspective" },
    { 0x18927f0, 11, {0x4c,0x8b,0xdc,0x55,0x56,0x41,0x56,0x48,0x83,0xec,0x70}, "movie draw" },
    { 0x17e32f3,  8, {0xf3,0x0f,0x59,0x0d,0x5d,0xa6,0xc7,0x00}, "aspect 1" },
    { 0x1891102,  8, {0xf3,0x0f,0x59,0x0d,0x4e,0xc8,0xbc,0x00}, "aspect 2" },
    { 0x194c944,  8, {0xf3,0x0f,0x59,0x05,0x0c,0x10,0xb1,0x00}, "aspect 3" },
    { 0x1892980,  8, {0x66,0x0f,0x6e,0x05,0x28,0xc5,0xa1,0x02}, "movie width" },
    { 0x19b5099,  5, {0xe8,0x32,0x0f,0xee,0xff}, "camera 1" },
    { 0x19ab5e3,  5, {0xe8,0xe8,0xa9,0xee,0xff}, "camera 2" },
    { 0x199b38b,  5, {0xe8,0x40,0xac,0xef,0xff}, "camera 3" },
    { 0x194ac90, 14, {0x40,0x55,0x48,0x8d,0x6c,0x24,0xa9,0x48,0x81,0xec,0xd0,0x00,0x00,0x00}, "interface update" },
    { 0x12a0760, 16, {0x48,0x8b,0xc4,0x44,0x89,0x40,0x18,0x55,0x56,0x57,0x41,0x54,0x41,0x55,0x41,0x56}, "marker update" },
    { 0x12a0981,  9, {0xf3,0x45,0x0f,0x10,0xa5,0xbc,0x00,0x00,0x00}, "marker width" },
    { 0x1954400, 16, {0x48,0x8b,0xc4,0x41,0x54,0x41,0x56,0x41,0x57,0x48,0x81,0xec,0x60,0x02,0x00,0x00}, "interface call" },
    { 0x20d8bc0, 16, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x48}, "GetVariable" },
    { 0x20dfc90, 16, {0x48,0x89,0x5c,0x24,0x08,0x48,0x89,0x6c,0x24,0x10,0x48,0x89,0x74,0x24,0x18,0x57}, "SetVariable" },
    { 0x11ff0ba,  8, {0x41,0xc6,0x84,0x0e,0x70,0x02,0x00,0x00}, "camera layers" },
};
static bool WideReadable(const BYTE* p) {
    MEMORY_BASIC_INFORMATION mi{};
    return VirtualQuery(p, &mi, sizeof mi) && mi.State == MEM_COMMIT && !(mi.Protect & (PAGE_NOACCESS | PAGE_GUARD));
}
static const char* WideMismatch() {
    for (auto& s : kWideSigs) { const BYTE* p = WIDE_BASE + s.rva; if (!WideReadable(p) || !WideReadable(p + s.n) || memcmp(p, s.b, s.n)) return s.name; }
    return nullptr;
}
static void* AllocNear(BYTE* base) {   // must be reachable with a 32-bit displacement from the game's code
    for (UINT_PTR a = ((UINT_PTR)base & ~(UINT_PTR)0xffff) - 0x10000, end = (UINT_PTR)base - 0x60000000; a > end; a -= 0x10000)
        if (void* p = VirtualAlloc((void*)a, 4096, MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE)) return p;
    return nullptr;
}
static bool PatchDisp(DWORD rvaInsn, volatile void* target) {   // 8-byte instruction, disp32 is its last 4 bytes
    BYTE* i = WIDE_BASE + rvaInsn; INT64 d = (BYTE*)target - (i + 8);
    if (d != (INT32)d) return false;
    DWORD op; if (!VirtualProtect(i, 8, PAGE_EXECUTE_READWRITE, &op)) return false;
    *(INT32*)(i + 4) = (INT32)d;
    VirtualProtect(i, 8, op, &op); FlushInstructionCache(GetCurrentProcess(), i, 8); return true;
}
// Called when the game creates its D3D11 device (its code is decrypted by then) and retried at Present.
static void WideInstall(const char* when) {
    if (!g_wide || g_wideState) return;
    static int tries = 0; tries++;
    if (const char* bad = WideMismatch()) {
        if (tries == 1) Log("ultrawide: game code not recognised yet at %s (%s)", when, bad);
        if (tries > 600) { g_wideState = -1; Log("ultrawide: game code not recognised (%s), different Sunset.exe version? ultrawide support is OFF", bad); }
        return;
    }
    g_wideState = -1;
    if (!g_cells && !(g_cells = (WideCells*)AllocNear(WIDE_BASE))) { Log("ultrawide: no memory near the game, OFF"); return; }
    g_cells->aspect9 = 16.0f; g_cells->movieW = WideInt(RVA_VIEW_W);
    struct { DWORD rva; void* det; void** org; } hk[] = {
        { RVA_RESCHANGE, (void*)h_ResChange, (void**)&o_ResChange }, { RVA_SCREENINIT, (void*)h_ScreenInit, (void**)&o_ScreenInit },
        { RVA_SETPERSP, (void*)h_SetPersp, (void**)&o_SetPersp }, { RVA_DRAWMOVIE, (void*)h_DrawMovie, (void**)&o_DrawMovie },
        { RVA_GUIUPDATE, (void*)h_GuiUpdate, (void**)&o_GuiUpdate }, { RVA_POIUPDATE, (void*)h_PoiUpdate, (void**)&o_PoiUpdate },
        { RVA_GUIINVOKE, (void*)h_GuiInvoke, (void**)&o_GuiInvoke },   // the last two only with HudWide
    };
    const int core = 4, total = (int)(sizeof hk / sizeof hk[0]), count = g_wideHud ? total : core + 1;
    int made = 0; MH_STATUS s = MH_OK;
    for (; made < count; made++) { s = MH_CreateHook(WIDE_BASE + hk[made].rva, hk[made].det, hk[made].org); if (s != MH_OK) break; }
    if (s != MH_OK) { for (int i = 0; i < made; i++) MH_RemoveHook(WIDE_BASE + hk[i].rva); Log("ultrawide: hook failed (%s), OFF", MH_StatusToString(s)); return; }
    UpdateAspect("found");
    bool ok = PatchDisp(0x1892980, &g_cells->movieW);
    for (int i = 0; i < count; i++) ok &= MH_EnableHook(WIDE_BASE + hk[i].rva) == MH_OK;
    if (ok) ok = PatchDisp(0x17e32f3, &g_cells->aspect9) && PatchDisp(0x1891102, &g_cells->aspect9) && PatchDisp(0x194c944, &g_cells->aspect9);
    g_wideState = ok ? 1 : -1;
    Log("ultrawide: installed at %s: %s (AdaptiveFOV=%d CutsceneBars=%d HudWide=%d MenuWide=%d)", when, ok ? "OK" : "INCOMPLETE", g_wideFov, g_wideBars, g_wideHud, g_wideMenu);
}
// Paint the side bars over the finished frame, right before it is shown.
static void WideBars(IDXGISwapChain* sc) {
    if (!g_wide) return;
    if (!g_wideState) WideInstall("Present");
    if (g_wideState != 1) return;
    int layer = WideInt(RVA_CAMLAYER); static int lastLayer = -100, logged = 0;
    if (layer != lastLayer) {
        static const char* names[] = { "vanity UI", "CUTSCENE", "gameplay", "frontend" };
        if (logged < 400) { logged++; Log("ultrawide: camera %s", layer >= 0 && layer < 4 ? names[layer] : "none"); }
        lastLayer = layer;
    }
    bool movie = InterlockedExchange(&g_movieFrame, 0) != 0;
    static bool lastMovie = false; if (movie != lastMovie) { if (logged < 400) { logged++; Log("ultrawide: fullscreen movie %s", movie ? "started" : "ended"); } lastMovie = movie; }
    if (!(movie || (g_wideBars && layer == 1))) return;
    ID3D11Texture2D* bb = nullptr; ID3D11Device* dev = nullptr; ID3D11DeviceContext* ctx = nullptr;
    static ID3D11Texture2D* black = nullptr; static D3D11_TEXTURE2D_DESC bd{};   // black strip, kept between frames
    static ID3D11Device* blackDev = nullptr; static bool told = false, warned = false;
    HRESULT r = sc->GetBuffer(0, __uuidof(ID3D11Texture2D), (void**)&bb);
    if (SUCCEEDED(r)) {
        D3D11_TEXTURE2D_DESC d; bb->GetDesc(&d);
        UINT mw = (UINT)(d.Height * 16ULL / 9), bar = d.Width > mw ? (d.Width - mw) / 2 : 0, right = d.Width - mw - bar;
        if (bar > 0) {
            bb->GetDevice(&dev); dev->GetImmediateContext(&ctx);
            if (!black || blackDev != dev || bd.Width != right || bd.Height != d.Height || bd.Format != d.Format) {
                if (black) { black->Release(); black = nullptr; }
                bd = d; bd.Width = right; bd.MipLevels = bd.ArraySize = 1; bd.SampleDesc.Count = 1; bd.SampleDesc.Quality = 0;
                bd.Usage = D3D11_USAGE_DEFAULT; bd.BindFlags = D3D11_BIND_SHADER_RESOURCE; bd.CPUAccessFlags = 0; bd.MiscFlags = 0;
                std::vector<BYTE> zero((size_t)right * 16 * d.Height, 0);   // 16 bytes per pixel covers every format
                D3D11_SUBRESOURCE_DATA init{ zero.data(), right * 16, 0 };
                r = dev->CreateTexture2D(&bd, &init, &black); blackDev = dev;
            }
            if (SUCCEEDED(r) && black) {
                D3D11_BOX lb = { 0, 0, 0, bar, d.Height, 1 };
                ctx->CopySubresourceRegion(bb, 0, 0, 0, 0, black, 0, &lb);
                ctx->CopySubresourceRegion(bb, 0, bar + mw, 0, 0, black, 0, nullptr);
                if (!told) { told = true; Log("ultrawide: side bars drawn, %u px each side of a %ux%u picture", bar, mw, d.Height); }
            }
        }
    }
    if (FAILED(r) && !warned) { warned = true; Log("ultrawide: could not draw side bars, hr=0x%08lx", (unsigned long)r); }
    if (ctx) ctx->Release();
    if (dev) dev->Release();
    if (bb) bb->Release();
}
