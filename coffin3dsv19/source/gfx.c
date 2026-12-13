// Graficos: texturas .t3x (citro2d), cache, texto
#include "tc.h"
#include <3ds.h>
#include <citro2d.h>

#define MAX_TEX 320
struct Tex {
    C2D_SpriteSheet sheet; C2D_Image img;
    int w, h; uint32_t last, hash; bool used, pinned;
    char key[96];
};
static struct Tex g_tex[MAX_TEX];
static int g_ntex;
static C3D_RenderTarget *g_top, *g_topR, *g_bot;
static float s_slider, s_dx; static int s_eye;
static struct { uint32_t h; float r; } *g_mul; static int g_nmul; static float g_defmul = 1.0f;
static C2D_TextBuf g_fbuf, g_mbuf, g_sbuf;
static C2D_Text g_mtext[160];
static int g_nm;
static float g_z;

static float nz(void) { g_z += 0.00004f; if (g_z > 0.95f) g_z = 0.95f; return g_z; }

static void mul_load(void);
void gfx_init(void) {
    gfxInitDefault();
    C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
    C2D_Init(C2D_DEFAULT_MAX_OBJECTS);
    C2D_Prepare();
    g_top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
    g_topR = C2D_CreateScreenTarget(GFX_TOP, GFX_RIGHT);
    g_bot = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
    gfxSet3D(false);
    g_fbuf = C2D_TextBufNew(3500);
    g_mbuf = C2D_TextBufNew(6000);
    g_sbuf = C2D_TextBufNew(600);
    mul_load();
}
void gfx_exit(void) {
    for (int i = 0; i < g_ntex; i++) if (g_tex[i].used && g_tex[i].sheet) C2D_SpriteSheetFree(g_tex[i].sheet);
    C2D_TextBufDelete(g_fbuf); C2D_TextBufDelete(g_mbuf); C2D_TextBufDelete(g_sbuf);
    C2D_Fini(); C3D_Fini(); gfxExit();
}
void gfx_frame_begin(void) {
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    gfx_blend(0);
    C2D_TextBufClear(g_fbuf);
    g_z = 0.02f;
}
void gfx_frame_end(void) { C3D_FrameEnd(0); }
void gfx_target(int bottom) {
    C3D_RenderTarget *t = bottom ? g_bot : g_top;
    s_dx = 0; s_eye = 0;
    C2D_TargetClear(t, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(t);
    g_z = 0.02f;
}
void gfx_stereo(float slider) { s_slider = slider; }
bool gfx_stereo_on(void) { return s_slider > 0.0f; }
void gfx_depth(float d) { s_dx = (s_eye == 0 ? 1.0f : -1.0f) * s_slider * d; }
void gfx_target_eye(int eye) {
    s_eye = eye ? 1 : 0; s_dx = 0;
    C3D_RenderTarget *t = eye ? g_topR : g_top;
    C2D_TextBufClear(g_fbuf);
    C2D_TargetClear(t, C2D_Color32(0, 0, 0, 255));
    C2D_SceneBegin(t);
    g_z = 0.02f;
}
float gfx_gpu_ms(void) { return C3D_GetDrawingTime(); }
float gfx_cpu_ms(void) { return C3D_GetProcessingTime(); }
int gfx_tex_count(void) { int n = 0; for (int i = 0; i < g_ntex; i++) if (g_tex[i].used) n++; return n; }

/* ------------------------------------------------------------ texturas */
static uint32_t hs(const char *s) { uint32_t h = 2166136261u; while (*s) { h ^= (unsigned char)*s++; h *= 16777619u; } return h; }

/* img/texmul.txt (lo escribe convert_assets.py): 1a linea = factor de resolucion general de las texturas
   (1.0 = tamano normal, 1.5 = 50% mas pixeles...); las demas = "hash factor" de las que difieren. El juego
   sigue usando medidas "logicas" (como antes); la textura mas grande solo se ve mas nitida. */
static void mul_load(void) {
    FILE *f = fopen(ROOT "img/texmul.txt", "rb");
    if (!f) return;
    char ln[96];
    if (fgets(ln, sizeof ln, f)) { float v = (float)atof(ln); if (v >= 0.5f && v <= 8.0f) g_defmul = v; }
    int cap = 0;
    while (fgets(ln, sizeof ln, f)) {
        unsigned long h; float r;
        if (sscanf(ln, "%lu %f", &h, &r) != 2 || r <= 0.05f) continue;
        if (g_nmul >= cap) { cap = cap ? cap * 2 : 512; g_mul = realloc(g_mul, (size_t)cap * sizeof *g_mul); if (!g_mul) { g_nmul = 0; break; } }
        g_mul[g_nmul].h = (uint32_t)h; g_mul[g_nmul].r = r; g_nmul++;
    }
    fclose(f);
}
static float mul_of(uint32_t h) { for (int i = 0; i < g_nmul; i++) if (g_mul[i].h == h) return g_mul[i].r; return g_defmul; }

Tex *tex_get(const char *cat, const char *name) {
    if (!name || !name[0]) return NULL;
    char key[96]; snprintf(key, sizeof key, "%s/%s", cat, name);
    uint32_t h = hs(key);
    int freeSlot = -1;
    for (int i = 0; i < g_ntex; i++) {
        struct Tex *t = &g_tex[i];
        if (!t->used) { if (freeSlot < 0) freeSlot = i; continue; }
        if (t->hash == h && !strcmp(t->key, key)) { t->last = g_frames; return t->sheet ? t : NULL; }
    }
    char path[200];
    snprintf(path, sizeof path, ROOT "img/%s/%s.t3x", cat, name);
    int slot = freeSlot;
    if (slot < 0) { if (g_ntex >= MAX_TEX) { logf_("TEX: tabla llena (%s)", key); return NULL; } slot = g_ntex++; }
    struct Tex *t = &g_tex[slot];
    memset(t, 0, sizeof *t);
    FILE *f = fopen(path, "rb");
    if (!f) { t->used = true; t->hash = h; t->last = g_frames; snprintf(t->key, sizeof t->key, "%s", key); logf_("TEX: falta %s", path); return NULL; }
    fclose(f);
    C2D_SpriteSheet sh = C2D_SpriteSheetLoad(path);
    if (!sh) { logf_("TEX: error al cargar %s (RAM lineal libre %u)", path, (unsigned)linearSpaceFree()); return NULL; }
    t->sheet = sh; t->img = C2D_SpriteSheetGetImage(sh, 0);
    { float m = !strcmp(key, "system/font") ? 1.0f : mul_of(h);   /* la fuente (crear_fuente.py) siempre va a tamano 1:1 */ t->w = (int)((float)t->img.subtex->width / m + 0.5f); t->h = (int)((float)t->img.subtex->height / m + 0.5f); if (t->w < 1) t->w = 1; if (t->h < 1) t->h = 1; }
    t->used = true; t->hash = h; t->last = g_frames; snprintf(t->key, sizeof t->key, "%s", key);
    return t;
}
int tex_w(const Tex *t) { return t ? t->w : 0; }
int tex_h(const Tex *t) { return t ? t->h : 0; }

/* se llama al inicio del frame (nada en cola de dibujo) */
void tex_flush_unused(void) {
    bool lowmem = linearSpaceFree() < 9u * 1024 * 1024;
    for (int pass = 0; pass < 8; pass++) {
        int worst = -1; uint32_t age = 0;
        for (int i = 0; i < g_ntex; i++) {
            struct Tex *t = &g_tex[i];
            if (!t->used || !t->sheet || t->pinned) continue;
            uint32_t a = g_frames - t->last;
            if (a < 3) continue;
            if (a > age) { age = a; worst = i; }
        }
        if (worst < 0) break;
        if (!lowmem && age < 1500) break;
        C2D_SpriteSheetFree(g_tex[worst].sheet);
        g_tex[worst].used = false; g_tex[worst].sheet = NULL;
        lowmem = linearSpaceFree() < 9u * 1024 * 1024;
    }
}

static void draw_core2(Tex *t, float x, float y, float w, float h, float fx, float fy, float fw, float fh, int alpha, bool flip, uint32_t tintc,
                       bool mix, float cx, float cy, float angle);
static void draw_core(Tex *t, float x, float y, float w, float h, float fx, float fy, float fw, float fh, int alpha, bool flip, uint32_t tintc) {
    draw_core2(t, x, y, w, h, fx, fy, fw, fh, alpha, flip, tintc, false, 0, 0, 0);
}
void tex_draw_xf(Tex *t, float px, float py, float ax, float ay, float w, float h, float fx, float fy, float fw, float fh,
                 float angle, int alpha, bool flipx, uint32_t tint) {
    if (angle == 0.0f) { draw_core2(t, px - ax, py - ay, w, h, fx, fy, fw, fh, alpha, flipx, tint, true, 0, 0, 0); return; }
    draw_core2(t, px, py, w, h, fx, fy, fw, fh, alpha, flipx, tint, true, ax, ay, angle);
}
/* angle != 0: (x,y) es el punto de giro y (cx,cy) ese punto dentro del rectangulo (como C2D_DrawParams).
   mix: el alfa del tinte es CUANTO se mezcla el color (0..255) y la opacidad es 'alpha'; sin mix (tex_blit) el tinte
   sustituye el color y su alfa multiplica la opacidad (siluetas). */
static void draw_core2(Tex *t, float x, float y, float w, float h, float fx, float fy, float fw, float fh, int alpha, bool flip, uint32_t tintc,
                       bool mix, float cx, float cy, float angle) {
    if (!t || alpha <= 0 || w <= 0 || h <= 0 || fw <= 0 || fh <= 0) return;
    if (alpha > 255) alpha = 255;
    Tex3DS_SubTexture st = *t->img.subtex;
    float u0 = st.left, u1 = st.right, v0 = st.top, v1 = st.bottom;
    float a0 = fx / (float)t->w, a1 = (fx + fw) / (float)t->w;
    float b0 = fy / (float)t->h, b1 = (fy + fh) / (float)t->h;
    float l = u0 + (u1 - u0) * a0, r = u0 + (u1 - u0) * a1;
    float tp = v0 + (v1 - v0) * b0, bt = v0 + (v1 - v0) * b1;
    if (flip) { float s = l; l = r; r = s; }
    st.left = l; st.right = r; st.top = tp; st.bottom = bt;
    st.width = (u16)(fw + 0.5f); st.height = (u16)(fh + 0.5f);
    C2D_Image im = { t->img.tex, &st };
    C2D_DrawParams p = { { floorf(x + s_dx + 0.5f), floorf(y + 0.5f), w, h }, { 0, 0 }, nz(), 0.0f };
    if (angle != 0.0f) { p.pos.x = x + s_dx; p.pos.y = y; p.center.x = cx; p.center.y = cy; p.angle = angle; }
    if (tintc && mix) {
        float k = (float)((tintc >> 24) & 255) / 255.0f;
        C2D_ImageTint tint;
        C2D_PlainImageTint(&tint, (tintc & 0x00FFFFFFu) | ((uint32_t)alpha << 24), k);
        C2D_DrawImage(im, &p, &tint);
    } else if (tintc) {
        uint32_t ca = ((tintc >> 24) & 255) * (uint32_t)alpha / 255;
        C2D_ImageTint tint;
        C2D_PlainImageTint(&tint, (tintc & 0x00FFFFFFu) | (ca << 24), 1.0f);
        C2D_DrawImage(im, &p, &tint);
    } else if (alpha < 255) { C2D_ImageTint tint; C2D_AlphaImageTint(&tint, alpha / 255.0f); C2D_DrawImage(im, &p, &tint); }
    else C2D_DrawImage(im, &p, NULL);
}
void tex_pin(Tex *t) { if (t) t->pinned = true; }
void tex_draw(Tex *t, float x, float y, int alpha, bool flipx) { if (t) draw_core(t, x, y, (float)t->w, (float)t->h, 0, 0, (float)t->w, (float)t->h, alpha, flipx, 0); }
void tex_draw_ex(Tex *t, float x, float y, float w, float h, int alpha, bool flipx) { if (t) draw_core(t, x, y, w, h, 0, 0, (float)t->w, (float)t->h, alpha, flipx, 0); }
void tex_draw_sub(Tex *t, float x, float y, int fx, int fy, int fw, int fh, int alpha, bool flipx) {
    draw_core(t, x, y, (float)fw, (float)fh, (float)fx, (float)fy, (float)fw, (float)fh, alpha, flipx, 0);
}
void tex_blit(Tex *t, float dx, float dy, float dw, float dh, float sx, float sy, float sw, float sh, int alpha, uint32_t tint) {
    draw_core(t, dx, dy, dw, dh, sx, sy, sw, sh, alpha, false, tint);
}

/* modos de mezcla de las imagenes de evento (RPG Maker: 0 normal, 1 aditivo, 2 multiplicar, 3 pantalla).
   Se vacia la cola de citro2d antes de cambiar el estado para no afectar a lo ya encolado. */
void gfx_blend(int mode) {
    static int cur = 0;
    if (mode < 0 || mode > 3) mode = 0;
    if (mode == cur) return;
    C2D_Flush();
    switch (mode) {
        case 1: C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE); break;
        case 2: C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA); break;
        case 3: C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_COLOR, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA); break;
        default: C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_ONE, GPU_ONE_MINUS_SRC_ALPHA); break;
    }
    cur = mode;
}

/* ------------------------------------------------------------ primitivas */
void gfx_rect(float x, float y, float w, float h, uint32_t rgba) {
    if ((rgba >> 24) == 0) return;
    C2D_DrawRectSolid(floorf(x + s_dx + 0.5f), floorf(y + 0.5f), nz(), w, h, rgba);
}

/* ------------------------------------------------------------ fuente bitmap (opcional) */
typedef struct { uint16_t x, y; uint8_t w, h; int8_t xo, yo; uint16_t adv16; } Glyph;
#define GT_N 0x2800
static Glyph *g_gt;
static bool g_bmf;
static float g_bm_lh = 14.0f;

static Tex *bm_tex(void) { return tex_get("system", "font"); }

void gfx_font_init(void) {
    size_t n = 0;
    char *b = read_file(ROOT "font.json", &n);
    if (!b) { logf_("FUENTE: no hay font.json, se usa la fuente del sistema"); return; }
    Arena a = { NULL };
    const JV *root = json_parse(&a, b, n);
    free(b);
    if (!root) { logf_("FUENTE: font.json invalido"); arena_free(&a); return; }
    g_gt = (Glyph *)calloc(GT_N, sizeof(Glyph));
    g_bm_lh = (float)jnum(jget(root, "lineHeight"), 14);
    const JV *gl = jget(root, "glyphs");
    for (int i = 0; i < jlen(gl); i++) {
        const JV *e = &gl->u.items[i];
        int cp = atoi(e->key ? e->key : "0");
        if (cp <= 0 || cp >= GT_N) continue;
        Glyph *g = &g_gt[cp];
        g->x = (uint16_t)jint(jat(e, 0), 0); g->y = (uint16_t)jint(jat(e, 1), 0);
        g->w = (uint8_t)jint(jat(e, 2), 0); g->h = (uint8_t)jint(jat(e, 3), 0);
        g->xo = (int8_t)jint(jat(e, 4), 0); g->yo = (int8_t)jint(jat(e, 5), 0);
        g->adv16 = (uint16_t)jint(jat(e, 6), 0);
    }
    arena_free(&a);
    Tex *t = bm_tex();
    if (!t) { logf_("FUENTE: falta img/system/font.t3x"); free(g_gt); g_gt = NULL; return; }
    tex_pin(t);
    g_bmf = true;
}

static unsigned next_cp(const char **ps) {
    const unsigned char *s = (const unsigned char *)*ps;
    unsigned c = *s++;
    if (c >= 0xF0 && s[0]) { c = ((c & 7) << 18) | ((s[0] & 63) << 12) | ((s[1] & 63) << 6) | (s[2] & 63); s += 3; }
    else if (c >= 0xE0 && s[0]) { c = ((c & 15) << 12) | ((s[0] & 63) << 6) | (s[1] & 63); s += 2; }
    else if (c >= 0xC0 && s[0]) { c = ((c & 31) << 6) | (s[0] & 63); s += 1; }
    *ps = (const char *)s;
    return c;
}
static const Glyph *glyph_of(unsigned cp) {
    if (cp < GT_N && g_gt[cp].adv16) return &g_gt[cp];
    if (g_gt['?'].adv16) return &g_gt['?'];
    return NULL;
}
static float bm_width(const char *s, float r) {
    float w = 0;
    while (*s) { unsigned cp = next_cp(&s); const Glyph *g = glyph_of(cp); if (g) w += (float)g->adv16 / 16.0f * r; }
    return w;
}
static void bm_draw(const char *s, float x, float y, float r, uint32_t col) {
    Tex *t = bm_tex();
    if (!t) return;
    float x0 = x;
    while (*s) {
        unsigned cp = next_cp(&s);
        if (cp == '\n') { x = x0; y += g_bm_lh * r; continue; }
        const Glyph *g = glyph_of(cp);
        if (!g) continue;
        if (g->w && g->h) draw_core(t, x + (float)g->xo * r, y + (float)g->yo * r, (float)g->w * r, (float)g->h * r, g->x, g->y, g->w, g->h, 255, false, col ? col : 0xFFFFFFFFu);
        x += (float)g->adv16 / 16.0f * r;
    }
}
static char g_mpool[12000]; static int g_mpn;

/* ------------------------------------------------------------ texto */
/* cache de textos ya analizados: evita C2D_TextParse/Optimize en cada frame */
#define CT_N 300
#define CT_KEY 96
static C2D_TextBuf g_cbuf;
static struct { uint32_t h; char s[CT_KEY]; C2D_Text t; } g_ct[CT_N];
static int g_nct, g_ctUsed;

static C2D_Text *ct_get(const char *s) {
    size_t n = strlen(s);
    if (n >= CT_KEY) return NULL;
    uint32_t h = hs(s);
    for (int i = 0; i < g_nct; i++) if (g_ct[i].h == h && !strcmp(g_ct[i].s, s)) return &g_ct[i].t;
    if (!g_cbuf) g_cbuf = C2D_TextBufNew(7000);
    if (g_nct >= CT_N || g_ctUsed + (int)n + 2 > 6900) { C2D_TextBufClear(g_cbuf); g_nct = 0; g_ctUsed = 0; }
    int i = g_nct++;
    g_ct[i].h = h; memcpy(g_ct[i].s, s, n + 1);
    C2D_TextParse(&g_ct[i].t, g_cbuf, g_ct[i].s);
    C2D_TextOptimize(&g_ct[i].t);
    g_ctUsed += (int)n + 1;
    return &g_ct[i].t;
}

float gfx_text_w(const char *s, float scale) {
    if (g_bmf) return bm_width(s, scale / TS);
    C2D_Text *t = ct_get(s);
    float w = 0, h = 0;
    if (t) { C2D_TextGetDimensions(t, scale, scale, &w, &h); return w; }
    C2D_TextBufClear(g_sbuf);
    C2D_Text tmp;
    C2D_TextParse(&tmp, g_sbuf, s);
    C2D_TextGetDimensions(&tmp, scale, scale, &w, &h);
    return w;
}
void gfx_msgbuf_reset(void) { C2D_TextBufClear(g_mbuf); g_nm = 0; g_mpn = 0; }
void *gfx_text_make(const char *s) {
    if (g_bmf) {
        size_t l = strlen(s) + 1;
        if (g_mpn + (int)l > (int)sizeof g_mpool) g_mpn = 0;
        char *d = g_mpool + g_mpn; memcpy(d, s, l); g_mpn += (int)l;
        return d;
    }
    C2D_Text *t = &g_mtext[g_nm++ % 160];
    C2D_TextParse(t, g_mbuf, s);
    C2D_TextOptimize(t);
    return t;
}
void gfx_text_draw(void *h, float x, float y, float scale, uint32_t rgba) {
    if (!h) return;
    if (g_bmf) { bm_draw((const char *)h, x, y, scale / TS, rgba); return; }
    C2D_DrawText((C2D_Text *)h, C2D_WithColor, floorf(x + s_dx + 0.5f), floorf(y + 0.5f), nz(), scale, scale, rgba);
}
void gfx_text(float x, float y, float scale, uint32_t rgba, const char *s) {
    if (g_bmf && scale <= 0.43f) { bm_draw(s, x, y, scale / TS, rgba); return; }
    C2D_Text *t = ct_get(s);
    if (t) { C2D_DrawText(t, C2D_WithColor, floorf(x + s_dx + 0.5f), floorf(y + 0.5f), nz(), scale, scale, rgba); return; }
    C2D_Text tmp;
    C2D_TextParse(&tmp, g_fbuf, s);
    C2D_TextOptimize(&tmp);
    C2D_DrawText(&tmp, C2D_WithColor, floorf(x + s_dx + 0.5f), floorf(y + 0.5f), nz(), scale, scale, rgba);
}
