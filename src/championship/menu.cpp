// Puts an eighth panel into the Multiplayer menu. The menu is a SurfRide layout (ui_menu_xx.pac); it is edited in
// memory after loading: the upper row gets the frames of the lower one, so that four panels fit. The menu's code
// gets longer tables, and its state machine a stop at our set-up screen before the "How Many Players?" window.
#include "champ.h"
#include "hook.h"
#include "menu.h"
#include <stdlib.h>
#include <wchar.h>

template <class F> static F fn(uint32_t rva) { return (F)RVA(rva); }
enum { CHAMP = 7 }; // our index in the menu; the game's are 0 Versus, 1 Skill, 2 Swap, 3 Party, 4 Fusion, 5 Big Bang, 6 Challenge

// --- layout ---------------------------------------------------------------------------------------
#pragma pack(push, 1)
struct Cast { const char *name; uint32_t id, flags; void *data; int16_t child, sibling; uint32_t pad; void *user; };
struct Track { uint16_t type, count; uint32_t flags, first, last; struct Key *keys; };
struct Key { int32_t frame; float value; };
struct Motion { uint16_t cast, count; uint32_t pad; Track *tracks; };
struct Anim { const char *name; uint32_t id, count; uint64_t frames; Motion *motions; uint64_t r[2]; };
struct Layer { const char *name; uint32_t id, flags; uint64_t casts; Cast *cast; uint8_t *transform; uint64_t anims; Anim *anim; uint64_t r[2]; };
struct Scene { const char *name; uint32_t id, r0, r1, layers; Layer *layer; uint64_t rest[5]; };
struct Texture { const char *name, *file; uint32_t id; uint16_t w, h; uint32_t flags, crops; float (*crop)[4]; void *user; };
struct TexList { const char *name; uint32_t r, count; Texture *tex; void *user; };
struct Project { const char *name; uint32_t scenes, lists; Scene *scene; TexList *list; };
struct CropRef { uint16_t list, tex, crop; };
struct UserItem { const char *name; uint64_t type; void *value; };
struct User { uint64_t count; UserItem *item; };
#pragma pack(pop)
static_assert(sizeof(Cast) == 0x28 && sizeof(Track) == 0x18 && sizeof(Anim) == 0x30 && sizeof(Layer) == 0x48 && sizeof(Scene) == 0x48 &&
              sizeof(Texture) == 0x30 && sizeof(TexList) == 0x20, "file format");
enum { IMAGE_CROPS = 0x30, IMAGE_SIZE = 0x60, TRANSFORM = 0x40 };

struct Pool { uint8_t *p, *end; };
template <class T> static T *take(Pool &a, size_t n, const T *from) {
    size_t b = (n * sizeof(T) + 15) & ~(size_t)15;
    if ((size_t)(a.end - a.p) < b) return nullptr;
    T *r = (T *)a.p; a.p += b;
    if (from) memcpy((void *)r, from, n * sizeof(T));
    return r;
}
static bool same(const char *a, const char *b) { return a && b && !strcmp(a, b); }
static Layer *find_layer(Scene *s, const char *name) {
    for (uint32_t i = 0; s && i < s->layers; i++) if (same(s->layer[i].name, name)) return &s->layer[i];
    return nullptr;
}
static Cast *find_cast(Layer *l, const char *name) {
    for (uint64_t i = 0; l && i < l->casts; i++) if (same(l->cast[i].name, name)) return &l->cast[i];
    return nullptr;
}
static int cast_index(Layer *l, const char *name) { Cast *c = find_cast(l, name); return c ? (int)(c - l->cast) : -1; }

// Upper row, left to right: whose frame it borrows below, its text, its cell in the picture texture and its layer.
struct Column { const char *frame, *picture, *shadow, *text, *layer, *hit; int crop; };
static const Column COL[4] = {
    {"party_panel",    "party_panel2",    "party_panel_shadow",    "champ_mode",    "champ_panel",     "champ_panel_shadow",     7},
    {"mix_panel",      "mix_panel2",      "mix_panel_shadow",      "arcade_mode03", "champ_versus",    "classics_panel_shadow",  0},
    {"big_bang_panel", "big_bang_panel2", "big_bang_panel_shadow", nullptr,         "champ_skill",     "ability_panel_shadow",   1},
    {"tokoton_panel",  "tokoton_panel2",  "tokoton_panel_shadow",  nullptr,         "champ_swap",      "swap_panel_shadow",      2},
};
static const char *const OLD[4] = {nullptr, "classics_panel", "ability_panel", "swap_panel"};


static void *text_of(Layer *l) { // value of the "TEXT" user datum of the layer's caption
    for (uint64_t i = 0; i < l->casts; i++) if (User *u = (User *)l->cast[i].user)
        for (uint64_t j = 0; j < u->count; j++) if (same(u->item[j].name, "TEXT")) return u->item[j].value;
    return nullptr;
}

static bool patch_layout(uint8_t *raw) {
    uint8_t *pr = raw + 0x20 + 8 + *(uint32_t *)(raw + 0x24); // "SWTL" chunk, then "SWPR"
    if (memcmp(raw + 0x20, "SWTL", 4) || memcmp(pr, "SWPR", 4)) return false;
    Project *project = (Project *)(pr + *(uint32_t *)(pr + 8));
    uint32_t scenes = project->scenes, lists = project->lists;
    TexList *list = project->list;
    Scene *scene = project->scene, *menu = nullptr, *panels = nullptr;
    for (uint32_t i = 0; i < scenes; i++) {
        if (same(scene[i].name, "lay_topmenu")) menu = &scene[i];
        if (same(scene[i].name, "panel_minnade")) panels = &scene[i];
    }
    Layer *top = find_layer(menu, "lay_minnnade");
    if (!top || !panels) return false;
    if (find_cast(top, "panel08") || find_layer(panels, "champ_panel")) return true;
    if (top->casts != 16 || panels->layers != 7) { logf("menu layout: unexpected shape"); return false; }
    Texture *pic = nullptr; int pic_list = -1;
    for (uint32_t i = 0; i < lists; i++) if (same(list[i].name, "ui_minnade_word") && list[i].count) { pic = list[i].tex; pic_list = (int)i; }
    if (!pic || pic->crops != 7 || pic->w != 1400) { logf("menu layout: no picture texture"); return false; }

    enum { POOL = 64 * 1024 };
    Pool a; a.p = (uint8_t *)calloc(1, POOL); a.end = a.p + POOL;
    if (!a.p) return false;

    // 1. four layers for the upper row
    Layer *ls = take<Layer>(a, 11, nullptr);
    memcpy((void *)ls, panels->layer, 7 * sizeof(Layer));
    for (int c = 0; c < 4; c++) {
        const Column &k = COL[c];
        Layer *from = find_layer(panels, k.frame), *l = &ls[7 + c];
        int p = from ? cast_index(from, k.picture) : -1, s = from ? cast_index(from, k.shadow) : -1;
        if (p < 0 || s < 0) { logf("menu layout: %s is different", k.frame); free(a.end - POOL); return false; }
        *l = *from;
        l->name = k.layer; l->id = 0x7f00 + c;
        l->cast = take<Cast>(a, from->casts, from->cast);
        l->cast[s].name = k.hit;
        uint8_t *im = take<uint8_t>(a, IMAGE_SIZE, (uint8_t *)from->cast[p].data);
        CropRef *r = take<CropRef>(a, 1, *(CropRef **)(im + IMAGE_CROPS));
        if (r->list != pic_list) { logf("menu layout: %s uses another texture", k.picture); free(a.end - POOL); return false; }
        r->crop = (uint16_t)k.crop;
        *(CropRef **)(im + IMAGE_CROPS) = r;
        l->cast[p].data = im;
        Layer *old = OLD[c] ? find_layer(panels, OLD[c]) : nullptr;
        void *text = old ? text_of(old) : (void *)k.text;
        for (uint64_t i = 0; i < l->casts; i++) if (User *u = (User *)l->cast[i].user) {
            u = take<User>(a, 1, u); u->item = take<UserItem>(a, u->count, u->item); l->cast[i].user = u;
            for (uint64_t j = 0; j < u->count; j++) if (same(u->item[j].name, "TEXT")) {
                u->item[j].value = text;
                if (!c) { // "Championship" is longer than its cloud
                    if (l->transform == from->transform) l->transform = take<uint8_t>(a, l->casts * TRANSFORM, from->transform);
                    float *scale = (float *)(l->transform + i * TRANSFORM + 0x30);
                    scale[0] *= .84f; scale[1] *= .84f;
                }
            }
        }
    }
    // 2. the menu layer: two more casts, and new places for everything
    static const char *const REF[8] = {"panel01", "panel02", "panel03", "panel04", "panel05", "panel06", "panel07", "panel08"};
    static const char *const POS[8] = {"panel_01", "panel_02", "panel_03", "panel_04", "panel_05", "panel_06", "panel_07", "panel_08"};
    static const int COLUMN[8] = {1, 2, 3, 0, 1, 2, 3, 0}, UPPER[8] = {1, 1, 1, 0, 0, 0, 0, 1};
    enum { LIFT = 22, ROW = 316 }; // the lower row moves up a little; distance between the rows
    Cast *cs = take<Cast>(a, 18, nullptr);
    memcpy((void *)cs, top->cast, 16 * sizeof(Cast));
    int pos7 = cast_index(top, POS[6]), pos1 = cast_index(top, POS[0]), ref1 = cast_index(top, REF[0]);
    if (pos7 < 0 || pos1 < 0 || ref1 < 0) { free(a.end - POOL); return false; }
    cs[16] = cs[pos1]; cs[16].name = POS[7]; cs[16].id = 0x7f10; cs[16].child = 17; cs[16].sibling = -1;
    cs[17] = cs[ref1]; cs[17].name = REF[7]; cs[17].id = 0x7f11;
    cs[pos7].sibling = 16;
    uint8_t *tr = take<uint8_t>(a, 18 * TRANSFORM, nullptr);
    memcpy(tr, top->transform, 16 * TRANSFORM);
    memcpy(tr + 16 * TRANSFORM, tr + pos1 * TRANSFORM, TRANSFORM); memcpy(tr + 17 * TRANSFORM, tr + ref1 * TRANSFORM, TRANSFORM);
    static const int LAYER_OF[4] = {8, 9, 10, 7}; // panel01..03 and 08 -> new layers
    for (int q = 0; q < 4; q++) {
        int i = q == 3 ? 17 : cast_index(top, REF[q]);
        void **d = i < 0 ? nullptr : take<void *>(a, 3, (void **)cs[i].data);
        if (!d) { free(a.end - POOL); return false; }
        d[0] = &ls[LAYER_OF[q]]; cs[i].data = d;
    }
    // where the panels of each column rest, taken from the lower row
    float rest[4][2] = {};
    Anim *as = take<Anim>(a, top->anims, top->anim);
    for (uint64_t n = 0; n < top->anims; n++) if (same(as[n].name, "loop")) for (uint32_t m = 0; m < as[n].count; m++)
        for (int q = 3; q < 7; q++) if (cs[cast_index(top, POS[q])].id == as[n].motions[m].cast)
            for (int t = 0; t < 2; t++) rest[COLUMN[q]][t] = as[n].motions[m].tracks[t].keys[0].value;
    for (uint64_t n = 0; n < top->anims; n++) {
        const Anim &o = top->anim[n];
        Motion *ms = take<Motion>(a, o.count + 1, nullptr);
        memcpy((void *)ms, o.motions, o.count * sizeof(Motion));
        ms[o.count] = o.motions[0];
        ms[o.count].cast = 0x7f10;
        bool leaving = same(o.name, "back") || same(o.name, "out");
        // time each panel starts to move; columns go one after the other, the upper panel of each first
        for (uint32_t m = 0; m <= o.count; m++) {
            int q = -1;
            for (int z = 0; z < 7; z++) if (cs[cast_index(top, POS[z])].id == ms[m].cast) q = z;
            if (ms[m].cast == 0x7f10) q = 7;
            if (q < 0) continue;
            Track *ts = take<Track>(a, ms[m].count, ms[m].tracks);
            ms[m].tracks = ts;
            float goal[2] = {rest[COLUMN[q]][0], rest[COLUMN[q]][1] + LIFT + (UPPER[q] ? ROW : 0)};
            int start = (leaving ? 3 - COLUMN[q] : COLUMN[q]) * 14 + (UPPER[q] ? 0 : 7);
            if (start > 42) start = 42;
            for (int t = 0; t < ms[m].count && t < 2; t++) {
                Key *ks = take<Key>(a, ts[t].count, ts[t].keys);
                if (!ks) { free(a.end - POOL); return false; }
                // the end of the movement that lies on the screen is the one to correct
                bool in = same(o.name, "in") || same(o.name, "back");
                float delta = goal[t] - ks[in ? ts[t].count - 1 : 0].value;
                for (int i = 0; i < ts[t].count; i++) { ks[i].value += delta; if (ts[t].count > 1) ks[i].frame += start - (int)ts[t].first; }
                if (ts[t].count > 1) { ts[t].last += start - ts[t].first; ts[t].first = start; }
                ts[t].keys = ks;
            }
        }
        as[n].motions = ms; as[n].count = o.count + 1;
    }
    // 3. picture cells
    float(*cr)[4] = (float(*)[4])take<float>(a, 8 * 4, nullptr);
    if (!cr) { free(a.end - POOL); return false; }
    memcpy(cr, pic->crop, 7 * 16);
    for (int c = 0; c < 4; c++) {
        const float *q = MENU_CELL[c];
        float v[4] = {q[0] / 1400, q[1] / 1024, (q[0] + q[2]) / 1400, (q[1] + q[3]) / 1024};
        memcpy(cr[COL[c].crop], v, 16);
    }
    // everything is ready: switch over
    pic->crop = cr; pic->crops = 8;
    panels->layer = ls; panels->layers = 11;
    top->cast = cs; top->transform = tr; top->casts = 18; top->anim = as;
    logf("menu layout extended (%u bytes)", (unsigned)(a.p - (a.end - POOL)));
    return true;
}

static volatile bool g_ready; // the menu's tables have been extended
static void *(*orig_Load)(void *res, uint8_t flag);
static void *hk_Load(void *res, uint8_t flag) { // builds the runtime objects of a layout file
    uint8_t *raw = *(uint8_t **)((uint8_t *)res + 0x10);
    if (raw && !memcmp(raw, "SWIF", 4)) {
        uint8_t *t = raw + *(uint32_t *)(raw + 0x14);
        if (*(uint32_t *)(t + 0xc) != 1) { // what the original does first: turn offsets into pointers
            int32_t *o = (int32_t *)(t + 0x10);
            for (uint32_t i = *(uint32_t *)(t + 8); i; i--, o++) *(uint64_t *)(raw + *o) += (uint64_t)raw;
            *(uint32_t *)(t + 0xc) = 1;
        }
        if (g_ready && same((char *)raw + 0x30, "ui_mainmenu_img")) patch_layout(raw);
    }
    return orig_Load(res, flag);
}

// --- texts ----------------------------------------------------------------------------------------
struct Text { void *r[2]; void *style; const wchar_t *text; uint64_t len; uint64_t more[2]; };
static Text *(*orig_Text)(void *db, const char *key, int lang);
static Text *hk_Text(void *db, const char *key, int lang) {
    static const wchar_t NAME[] = L"Championship", NOTE[] = L"Build a playlist of modes, play them all with your friends, and win trophies to become the champion!";
    if (key && key[0] == 'c' && !strncmp(key, "champ_", 6)) {
        bool note = same(key, "champ_note");
        if (note || same(key, "champ_mode")) {
            static Text t[2];
            Text *base = orig_Text(db, note ? "arcade_note00" : "arcade_mode03", lang);
            if (!base) return nullptr;
            Text n = *base;
            n.text = note ? NOTE : NAME; n.len = wcslen(n.text);
            t[note] = n;
            return &t[note];
        }
    }
    return orig_Text(db, key, lang);
}

// --- the menu's states ----------------------------------------------------------------------------
enum : uint32_t { ST_CHOOSE = 0x3301e0, ST_PRESSED = 0x330ce0, ST_PLAYERS = 0x330920 };
typedef void *(*State)(uint8_t *menu, void *result, int *event); // events: -3 enter, -4 leave, 0 every frame
static State orig_Choose, orig_Pressed;
static bool g_popup, g_away, g_return; // the player window was opened from our screen / the panels are off the screen / we started

static void go(uint8_t *menu, uint32_t state) {
    struct alignas(16) { void *f; uint64_t ofs; void *thunk; uint8_t one, pad[7]; } d = {RVA(state), 0, RVA(0x10b8e0), 1, {}};
    fn<void (*)(void *, void *)>(0x3ec780)(*(void **)(menu + 0x200), &d);
}
static void *handled(void *result) { fn<void (*)(void *)>(0x4652c0)(result); return result; }
static void panels_leave(uint8_t *menu, bool leave) {
    if (leave == g_away) return;
    g_away = leave;
    void *l = **(void ***)(menu + 0x210);
    if (leave) fn<void (*)(void *, const char *)>(0x3fcbe0)(l, "next");
    else {
        fn<void (*)(void *)>(0x3fc2e0)(l);
        fn<void (*)(void *, const char *)>(0x3fd1c0)(l, "back");
        fn<void (*)(void *, const char *)>(0x3fd1c0)(l, "loop");
        fn<void (*)(void *)>(0x3fd050)(l);
    }
    fn<void (*)(void *, bool)>(0x3fd8b0)(*(void **)(menu + 0x258), !leave); // the explanation at the bottom
}
static void *hk_Pressed(uint8_t *menu, void *result, int *event) {
    // the state machine's own questions (-1, -2) must be answered with "not handled", or it asks forever
    if (menu[0x340] != CHAMP || (*event != -3 && *event != -4 && *event != 0)) return orig_Pressed(menu, result, event);
    if (*event == -3) {
        menu[0x341] = menu[0x343] = 0;
        menu[0x342] = fn<uint8_t (*)()>(0x2a45f0)();
        panels_leave(menu, true);
        champ_setup_open();
    } else if (*event == 0) {
        int r = champ_setup_result();
        if (r == SETUP_PLAY) { g_popup = true; go(menu, ST_PLAYERS); }
        else if (r == SETUP_CANCEL) { panels_leave(menu, false); go(menu, ST_CHOOSE); }
    }
    return handled(result);
}
static void *hk_Choose(uint8_t *menu, void *result, int *event) {
    if (*event == 0 && g_popup) { // the player window was cancelled: back to our screen
        g_popup = false;
        if (menu[0x340] == CHAMP) { go(menu, ST_PRESSED); return handled(result); }
    }
    return orig_Choose(menu, result, event);
}
static void (*orig_Start)(uint8_t *menu);
static void hk_Start(uint8_t *menu) {
    if (menu[0x340] != CHAMP) { orig_Start(menu); return; }
    int players = *(int *)(menu + 0x358), cpus = *(int *)(menu + 0x35c);
    logf("player window: %d players, %d cpus", players, cpus);
    g_popup = false; g_return = true;
    champ_start(players, cpus);
}

// --- picture texture ------------------------------------------------------------------------------
static CRITICAL_SECTION g_cs;
static uint8_t *g_tex;                          // the game's texture object that needs our picture
static ID3D11ShaderResourceView *g_ours;
enum { TEX_NAME = 0x50, TEX_VIEW = 0x48 /* owned */, TEX_ALIAS = 0x38 /* same pointer */ };

static void want_atlas(uint8_t *menu) {
    uint8_t *player = *(uint8_t **)(menu + 0x1c8), *project = player ? *(uint8_t **)(player + 0x48) : nullptr;
    if (!project) return;
    void ***lists = *(void ****)(project + 0x18);
    uint32_t n = *(uint32_t *)(project + 0x20);
    for (uint32_t i = 0; i < n; i++) {
        TexList *raw = (TexList *)lists[i][0];
        if (!raw || !same(raw->name, "ui_minnade_word")) continue;
        uint8_t *arr = (uint8_t *)lists[i][1], *t = arr ? **(uint8_t ***)(arr + 0x10) : nullptr;
        if (!t || strncmp((char *)t + TEX_NAME, "uiTENPEX_minnade_cap_word01", 27)) break;
        EnterCriticalSection(&g_cs);
        if (*(void **)(t + TEX_VIEW) != g_ours) g_tex = t;
        LeaveCriticalSection(&g_cs);
        return;
    }
    logf("menu pictures not found");
}
bool menu_atlas_wanted() { return g_tex != nullptr; }
void menu_atlas_make(ID3D11ShaderResourceView *(*make)(ID3D11ShaderResourceView *)) {
    EnterCriticalSection(&g_cs);
    if (g_tex) {
        ID3D11ShaderResourceView **slot = (ID3D11ShaderResourceView **)(g_tex + TEX_VIEW), **alias = (ID3D11ShaderResourceView **)(g_tex + TEX_ALIAS), *old = *slot;
        g_tex = nullptr;
        ID3D11ShaderResourceView *v = old && old == *alias ? make(old) : nullptr;
        if (v) { // the game releases this view with its texture; ours is one more reference, so its address stays unique
            static ID3D11ShaderResourceView *before; // the renderer may still have the old one queued: release it next time
            v->AddRef();
            if (g_ours) g_ours->Release();
            if (before) before->Release();
            before = old; g_ours = v; *slot = *alias = v;
            logf("menu pictures ready");
        } else logf("menu pictures failed");
    }
    LeaveCriticalSection(&g_cs);
}

static void (*orig_Init)(uint8_t *menu, void *a);
static void hk_Init(uint8_t *menu, void *a) {
    g_popup = g_away = false;
    if (g_return) menu[0x209] = CHAMP; // back from a championship: the cursor starts on it
    g_return = champ_running(); // paused: there will be another return
    orig_Init(menu, a);
    want_atlas(menu);
}

// --- patches --------------------------------------------------------------------------------------
static bool is(uint32_t rva, const char *hex) {
    uint8_t b[32];
    int n = 0;
    for (; *hex && n < 32; hex += 2) { char h[3] = {hex[0], hex[1], 0}; b[n++] = (uint8_t)strtoul(h, nullptr, 16); }
    return code_is(rva, b, n);
}
static bool disp_is(uint32_t rva, int at, uint32_t v) { return code_is(rva + at, &v, 4); }

bool menu_install() {
    // table uses: instruction, offset of its 32-bit displacement, the table it refers to
    static const struct { uint32_t at, ofs, table; } NAV[4] = {{0x3302d0, 4, 0x1d417b0}, {0x3302f7, 4, 0x1d417b4}, {0x33031e, 4, 0x1d417b8}, {0x330349, 4, 0x1d417bc}},
        NOTE[2] = {{0x32ee63, 4, 0x1d41708}, {0x3303da, 4, 0x1d41708}};
    bool ok = is(0x32e84e, "4a8b9423");
    ok = ok && disp_is(0x32e84e, 4, 0x1d416d0) && is(0x32e8cc, "4883fb38") && is(0x32efb0, "488b8e30020000488d55004c8b443c58") && is(0x32f03d, "4183fc07") &&
         is(0x32f87d, "488d05") && is(0x3303f4, "80bb400300000674") && is(0x32e4ba, "410f44c5") && is(0x32f860, "410f44c6") && is(0x3303b1, "0f44c6");
    for (auto &q : NAV) ok = ok && disp_is(q.at, q.ofs, q.table);
    for (auto &q : NOTE) ok = ok && disp_is(q.at, q.ofs, q.table);
    ok = ok && is(0x32e3c0, "48895c241848895424105556574154") && is(0x330ce0, "48895c241848896c24205748" "83ec60") && is(0x3301e0, "48895c24105556" "4156488d6c24b9") &&
         is(0x32f390, "48895c241048896c241848897424") && is(0x422930, "48895c2408574883ec20488bda488bf9") && is(0x394390, "48895c241048896c241848897c2420");
    if (!ok) { logf("menu code not recognised"); return false; }

    InitializeCriticalSection(&g_cs);
    uint8_t *mem = near_alloc(0x1000);
    if (!mem) return false;
    // the hooks do nothing until the menu has its extra panel, so stopping here is harmless
    ok = ok && hook(0x422930, 16, (void *)hk_Text, (void **)&orig_Text);
    ok = ok && hook(0x32e3c0, 15, (void *)hk_Init, (void **)&orig_Init);
    ok = ok && hook(0x330ce0, 15, (void *)hk_Pressed, (void **)&orig_Pressed);
    ok = ok && hook(0x3301e0, 14, (void *)hk_Choose, (void **)&orig_Choose);
    ok = ok && hook(0x32f390, 15, (void *)hk_Start, (void **)&orig_Start);
    ok = ok && hook(0x394390, 15, (void *)hk_Load, (void **)&orig_Load);
    if (!ok) return false;
    // tables of eight
    const char **names = (const char **)mem, **notes = names + 8, **hits = notes + 8;
    int32_t(*nav)[4] = (int32_t(*)[4])(hits + 8);
    static const char *const HIT[8] = {"classics_panel_shadow", "ability_panel_shadow", "swap_panel_shadow", "party_panel_shadow",
                                       "mix_panel_shadow", "big_bang_panel_shadow", "tokoton_panel_shadow", "champ_panel_shadow"};
    memcpy(names, RVA(0x1d416d0), 7 * 8); names[7] = "panel08";
    memcpy(notes, RVA(0x1d41708), 7 * 8); notes[7] = "champ_note";
    memcpy(hits, HIT, sizeof HIT);
    // up, down, left, right. Upper row 7 0 1 2, lower row 3 4 5 6
    static const int32_t STEP[8][4] = {{4, 4, 7, 1}, {5, 5, 0, 2}, {6, 6, 1, 7}, {7, 7, 6, 4}, {0, 0, 3, 5}, {1, 1, 4, 6}, {2, 2, 5, 3}, {3, 3, 2, 0}};
    memcpy(nav, STEP, sizeof STEP);
    auto disp = [](uint32_t at, const void *to) { int32_t d = (int32_t)((uint8_t *)to - g_base); patch_code(at, &d, 4); };
    disp(0x32e84e + 4, names);
    for (int i = 0; i < 4; i++) disp(NAV[i].at + NAV[i].ofs, (uint8_t *)nav + 4 * i);
    for (auto &q : NOTE) disp(q.at + q.ofs, notes);
    int32_t rel = (int32_t)((uint8_t *)notes - RVA(0x32f884));
    patch_code(0x32f880, &rel, 4);
    patch_code(0x32e8cf, "\x40", 1);           // eight panels
    patch_code(0x32f040, "\x08", 1);           // eight mouse areas
    patch_code(0x3303fb, "\x73", 1);           // no tips for Challenge ... and for us (je -> jae)
    patch_code(0x32e4bc, "\x43", 1); patch_code(0x32f862, "\x43", 1); patch_code(0x3303b2, "\x43", 1); // same for the "Tip" button
    // the names of the mouse areas come from the stack, where there is only room for seven
    uint8_t *c = mem + 0x800, *t = c;
    memcpy(t, RVA(0x32efb0), 11); t += 11;
    *t++ = 0x49; *t++ = 0xb8; memcpy(t, &hits, 8); t += 8;                      // mov r8, hits
    memcpy(t, "\x4d\x8b\x04\x38", 4); t += 4;                                   // mov r8, [r8 + rdi]
    uint8_t *back = RVA(0x32efc0);
    memcpy(t, "\xff\x25\0\0\0\0", 6); memcpy(t + 6, &back, 8);
    uint8_t j[16]; memset(j, 0x90, 16); j[0] = 0xe9; rel = (int32_t)(c - RVA(0x32efb5)); memcpy(j + 1, &rel, 4);
    patch_code(0x32efb0, j, 16);

    g_ready = true;
    return true;
}
