// Interfaz: mensajes, opciones, retratos, imagenes, efectos de pantalla
#include "tc.h"
#include <strings.h>
#include <ctype.h>

/* ============================================================ sistema */
void ui_se(int idx) {
    const JV *s = jat(jget(DB_SYSTEM, "sounds"), idx);
    const char *n = jstr(jget(s, "name"), "");
    if (n[0]) audio_play(AK_SE, n, jint(jget(s, "volume"), 90), jint(jget(s, "pitch"), 100), jint(jget(s, "pan"), 0));
}

static const uint32_t PAL[32] = {
    RGBA(211,208,192,255), RGBA(134,211,122,255), RGBA(236,131,195,255), RGBA(91,148,227,255),
    RGBA(153,204,255,255), RGBA(227,93,93,255), RGBA(238,234,114,255), RGBA(128,128,128,255),
    RGBA(90,90,90,255), RGBA(11,46,73,255), RGBA(92,20,6,255), RGBA(0,37,4,255),
    RGBA(9,21,30,255), RGBA(70,66,111,255), RGBA(32,26,4,255), RGBA(0,0,0,255),
    RGBA(10,10,10,255), RGBA(67,67,67,255), RGBA(19,19,19,255), RGBA(24,24,24,255),
    RGBA(18,18,18,255), RGBA(23,23,23,255), RGBA(155,155,155,255), RGBA(156,156,156,255),
    RGBA(128,255,128,255), RGBA(192,128,128,255), RGBA(128,128,255,255), RGBA(255,128,255,255),
    RGBA(0,160,64,255), RGBA(0,224,96,255), RGBA(160,96,224,255), RGBA(192,128,255,255) };

/* ============================================================ mensajes */
typedef struct { char s[170]; uint32_t col; void *h; float w; } Run;
typedef struct { Run r[6]; int n; float w; } Line;
#define MAXL 8
static struct {
    bool active; int frames, bg, pos;
    Line L[MAXL]; int nL; int align;
    char name[64]; void *nameh; float namew;
    char face[64]; int faceIdx;
    float y, h;
} M;
static float spaceW;
static struct Bust { bool used; char name[64]; float a, step, target; bool mirror, dying, fromMsg; } B[MAX_BUST];
static int s_idle;
static bool s_pendMirror[MAX_BUST];   /* \\bustMirror[n] llegado antes de que el retrato n exista */

static void line_add(Line *l, const char *word, float ww, uint32_t col, bool space) {
    Run *r = l->n ? &l->r[l->n - 1] : NULL;
    size_t wl = strlen(word);
    if (!r || r->col != col || strlen(r->s) + wl + 2 >= sizeof r->s) {
        if (l->n >= 6) return;
        r = &l->r[l->n++];
        r->s[0] = 0; r->col = col; r->w = 0;
        space = false;
        if (l->n > 1) { /* conserva el espacio entre runs */ strcpy(r->s, " "); }
    }
    if (space && r->s[0]) strcat(r->s, " ");
    strcat(r->s, word);
    l->w += ww + (space ? spaceW : 0);
}

static void new_line(void) { if (M.nL < MAXL - 1) { M.nL++; M.L[M.nL].n = 0; M.L[M.nL].w = 0; } }

static void apply_bust_tag(int n) {
    size_t l = strlen(M.face);
    if (l > 6 && !strcmp(M.face + l - 6, "[BUST]")) { bust_load(n, M.face); if (n >= 1 && n < MAX_BUST) B[n].fromMsg = true; }
}

static void parse_message(const char *raw) {
    if (spaceW <= 0) { spaceW = gfx_text_w("a a", TS) - gfx_text_w("aa", TS); if (spaceW < 2) spaceW = 3; }
    const float maxW = 268.0f - (M.face[0] && !strstr(M.face, "[BUST]") ? 52.0f : 0.0f);
    memset(M.L, 0, sizeof M.L);
    M.nL = 0; M.align = 1; M.name[0] = 0;
    uint32_t col = PAL[0];
    char word[160]; int wl = 0; uint32_t wcol = col; bool sp = false;
    #define FLUSH() do { if (wl) { word[wl] = 0; float ww = gfx_text_w(word, TS); Line *cl = &M.L[M.nL]; \
        if (cl->w > 0 && cl->w + spaceW + ww > maxW) { new_line(); cl = &M.L[M.nL]; sp = false; } \
        line_add(cl, word, ww, wcol, sp && cl->n); wl = 0; sp = false; } } while (0)
    for (const char *p = raw; *p;) {
        char c = *p;
        if (c == '\\') {
            p++;
            char e = *p;
            if (!e) break;
            if (!strncasecmp(p, "bustMirror[", 11) || !strncasecmp(p, "bustUnmirror[", 13)) {   /* \\bustMirror[n] / \\bustUnmirror[n]: carga el retrato del mensaje en el hueco n (si hace falta) y lo vuelve a poner reflejado o normal */
                bool mir = (p[4] == 'M' || p[4] == 'm');
                p += mir ? 11 : 13;
                int n = atoi(p); const char *q = strchr(p, ']'); p = q ? q + 1 : p;
                if (n >= 1 && n < MAX_BUST) {
                    s_pendMirror[n] = mir;
                    apply_bust_tag(n);
                    if (B[n].used && !B[n].dying) { B[n].mirror = mir; s_pendMirror[n] = false; }
                }
                continue;
            }
            if (isalpha((unsigned char)e)) {      /* codigos del juego tipo \\AdjustMirror[2]: como en MV, se traga el nombre entero y su [parametro] */
                const char *q = p; while (isalpha((unsigned char)*q)) q++;
                if (q - p >= 2 && *q == '[' && strncmp(p, "bust[", 5) != 0) {
                    const char *r = strchr(q, ']');
                    if (r) { static int warned; if (warned < 8) { warned++; logf_("TEXTO: codigo \\%.*s ignorado en: %.100s", (int)(r - p + 1), p, raw); } p = r + 1; continue; }
                }
            }
            if ((e == 'n') && p[1] == '<') {
                const char *q = strchr(p + 2, '>');
                if (q) { size_t l = (size_t)(q - (p + 2)); if (l >= sizeof M.name) l = sizeof M.name - 1; memcpy(M.name, p + 2, l); M.name[l] = 0; p = q + 1; continue; }
            }
            p++;
            if (e == 'c' || e == 'C') { int n = 0; if (*p == '[') { n = atoi(p + 1); const char *q = strchr(p, ']'); p = q ? q + 1 : p + 1; } FLUSH(); col = PAL[n & 31]; wcol = col; continue; }
            if (e == 'V' || e == 'v') { int n = 0; if (*p == '[') { n = atoi(p + 1); const char *q = strchr(p, ']'); p = q ? q + 1 : p + 1; } char b[16]; snprintf(b, sizeof b, "%d", g_var[n & 2047]); if (wl == 0) wcol = col; for (char *x = b; *x && wl < 150; x++) word[wl++] = *x; continue; }
            if (e == 'N' || e == 'n') { int n = 0; if (*p == '[') { n = atoi(p + 1); const char *q = strchr(p, ']'); p = q ? q + 1 : p + 1; } const char *nm = jstr(jget(jat(DB_ACTORS, n), "name"), ""); if (wl == 0) wcol = col; for (const char *x = nm; *x && wl < 150; x++) word[wl++] = *x; continue; }
            if (e == 'b' && !strncmp(p, "ust[", 4)) { int n = atoi(p + 4); const char *q = strchr(p, ']'); p = q ? q + 1 : p + 4; apply_bust_tag(n); continue; }
            if (e == 'f' || e == 'F') { if (*p) p++; continue; }     /* \fi \fr \fb: estilos de fuente */
            if (e == 'I' || e == 'i' || e == 'P' || e == 'p') { if (*p == '[') { const char *q = strchr(p, ']'); p = q ? q + 1 : p + 1; } continue; }
            if (e == '\\') { if (wl == 0) wcol = col; if (wl < 150) word[wl++] = '\\'; continue; }
            continue;     /* \. \| \! \^ \{ \} \$ \G ... */
        }
        if (c == '<') {
            if (!strncmp(p, "<center>", 8)) { M.align = 1; p += 8; continue; }
            if (!strncmp(p, "<left>", 6)) { M.align = 0; p += 6; continue; }
            if (!strncmp(p, "<right>", 7)) { M.align = 2; p += 7; continue; }
            if (!strncmp(p, "<br>", 4)) { FLUSH(); new_line(); p += 4; continue; }
            if (!strncmp(p, "<WordWrap>", 10)) { p += 10; continue; }
        }
        if (c == '\n') { FLUSH(); new_line(); sp = false; p++; continue; }
        if (c == ' ') { FLUSH(); sp = true; p++; continue; }
        if (wl == 0) wcol = col;
        if (wl >= 150) FLUSH();
        word[wl++] = c; p++;
    }
    FLUSH();
    #undef FLUSH
    if (M.nL < MAXL && (M.L[M.nL].n || M.nL == 0)) M.nL++;
    else if (M.nL == 0) M.nL = 1;
}

static void finalize_message(void) {
    gfx_msgbuf_reset();
    for (int i = 0; i < M.nL; i++) {
        Line *l = &M.L[i]; l->w = 0;
        for (int k = 0; k < l->n; k++) { Run *r = &l->r[k]; r->w = gfx_text_w(r->s, TS); r->h = gfx_text_make(r->s); l->w += r->w; }
    }
    M.nameh = NULL; M.namew = 0;
    if (M.name[0]) { const char *tn = name_tr(M.name); if (tn != M.name) snprintf(M.name, sizeof M.name, "%s", tn); }
    if (M.name[0]) { M.namew = gfx_text_w(M.name, TS); M.nameh = gfx_text_make(M.name); }
    M.h = (float)((M.nameh ? LH : 0) + M.nL * LH + 14);
    if (M.h < 34) M.h = 34;
    M.y = M.pos == 0 ? 10.0f : M.pos == 1 ? (SCR_H - M.h) / 2 : SCR_H - M.h - 20.0f;
}

void msg_show(const char *face, int faceIdx, int bg, int pos, const char *raw) {
    snprintf(M.face, sizeof M.face, "%s", face ? face : "");
    M.faceIdx = faceIdx; M.bg = bg; M.pos = pos; M.frames = 0;
    parse_message(raw);
    finalize_message();
    M.active = true; s_idle = 0;
}
bool msg_busy(void) { return M.active; }

/* ============================================================ opciones */
static struct { bool active; int n, idx, cancel, result; void *h[8]; float w; char s[8][96]; } C;

void choice_show(const char **items, int n, int cancel, int def) {
    if (!M.active) gfx_msgbuf_reset();
    if (n > 8) n = 8;
    C.n = n; C.cancel = cancel; C.idx = (def >= 0 && def < n) ? def : 0; C.result = -2; C.w = 0;
    for (int i = 0; i < n; i++) {
        snprintf(C.s[i], sizeof C.s[i], "%s", items[i]);
        C.h[i] = gfx_text_make(C.s[i]);
        float w = gfx_text_w(C.s[i], TS); if (w > C.w) C.w = w;
    }
    C.active = true;
}
/* Entrada de numeros (comando 103 de MV): izquierda/derecha eligen la cifra, arriba/abajo la cambian, A acepta. Usa la misma tira que las opciones. */
static struct { bool on; int digits, pos, d[8]; } NI;
static void ni_refresh(void) {
    char s[64]; int k = 0;
    for (int i = 0; i < NI.digits && k < 56; i++) k += snprintf(s + k, sizeof s - (size_t)k, i == NI.pos ? "<%d>" : " %d ", NI.d[i]);
    s[k] = 0;
    snprintf(C.s[0], sizeof C.s[0], "%s", s);
    C.h[0] = gfx_text_make(C.s[0]);
}
void numinput_show(int digits, int initial) {
    if (!M.active) gfx_msgbuf_reset();
    if (digits < 1) digits = 1;
    if (digits > 8) digits = 8;
    NI.on = true; NI.digits = digits; NI.pos = digits - 1;
    for (int i = digits - 1; i >= 0; i--) { NI.d[i] = initial % 10; initial /= 10; }
    C.n = 1; C.cancel = -1; C.idx = 0; C.result = -2; C.w = 0; C.active = true;
    ni_refresh();
}
bool choice_busy(void) { return C.active; }
int choice_result(void) { return C.result; }

static void choice_update(void) {
    if (!C.active) return;
    if (M.active && M.frames < 8) return;
    if (NI.on) {
        if (in_down & BTN_LEFT) { NI.pos = (NI.pos + NI.digits - 1) % NI.digits; ui_se(0); ni_refresh(); }
        if (in_down & BTN_RIGHT) { NI.pos = (NI.pos + 1) % NI.digits; ui_se(0); ni_refresh(); }
        if (in_down & BTN_UP) { NI.d[NI.pos] = (NI.d[NI.pos] + 1) % 10; ui_se(0); ni_refresh(); }
        if (in_down & BTN_DOWN) { NI.d[NI.pos] = (NI.d[NI.pos] + 9) % 10; ui_se(0); ni_refresh(); }
        if (in_down & BTN_OK) { int v = 0; for (int i = 0; i < NI.digits; i++) v = v * 10 + NI.d[i]; C.result = v; NI.on = false; C.active = false; M.active = false; ui_se(1); in_down &= ~BTN_OK; }
        return;
    }
    if (in_down & BTN_UP) { C.idx = (C.idx + C.n - 1) % C.n; ui_se(0); }
    if (in_down & BTN_DOWN) { C.idx = (C.idx + 1) % C.n; ui_se(0); }
    if (in_down & BTN_OK) { C.result = C.idx; C.active = false; M.active = false; ui_se(1); in_down &= ~BTN_OK; }
    else if ((in_down & BTN_CANCEL) && C.cancel != -1) { C.result = C.cancel; C.active = false; M.active = false; ui_se(2); in_down &= ~BTN_CANCEL; }
}

void msg_update(void) {
    if (!M.active) return;
    M.frames++;
    if (C.active) return;
    if (M.frames > 6 && ((in_down & (BTN_OK | BTN_CANCEL)) || ((in_held & BTN_FAST) && M.frames > 4))) {
        M.active = false;
        in_down &= ~(BTN_OK | BTN_CANCEL);
    }
}

/* ============================================================ retratos */


void bust_load(int n, const char *name) {
    if (n < 1 || n >= MAX_BUST) return;
    struct Bust *b = &B[n];
    if (b->used && !b->dying && !strcmp(b->name, name)) return;
    bool was = b->used && !b->dying;
    b->used = true; b->dying = false; b->fromMsg = false;
    snprintf(b->name, sizeof b->name, "%s", name);
    if (!was) { b->a = 0; b->mirror = s_pendMirror[n]; s_pendMirror[n] = false; }
    b->target = 255; b->step = 255.0f / 8.0f;
    tex_get("faces", name);
}
void bust_clear(int n, int frames) {
    if (n < 1 || n >= MAX_BUST || !B[n].used) return;
    B[n].dying = true; B[n].target = 0; B[n].step = frames > 0 ? 255.0f / (float)frames : 255.0f;
}
void bust_fade(int n, bool in, int frames) {
    if (n < 1 || n >= MAX_BUST || !B[n].used) return;
    B[n].target = in ? 255.0f : 0.0f; B[n].step = frames > 0 ? 255.0f / (float)frames : 255.0f;
}
void bust_mirror(int n) { if (n >= 1 && n < MAX_BUST) B[n].mirror = !B[n].mirror; }

/* ============================================================ imagenes */
static struct Pic { bool used; char name[48]; int origin, blend; float x, y, sx, sy, op; float tx, ty, tsx, tsy, top; int frames; } P[MAX_PIC + 1];

/* Registro de imagenes: UNA sola linea por (imagen, mapa, evento). Antes se escribia una linea
   (con fflush a la SD) en cada llamada, y los eventos paralelos del mapa 3 llaman a "mostrar
   imagen" en cada frame: eso hundia los FPS a 30 mientras duraba la busqueda de las pilas. */
static void pic_log_once(int id, const char *name) {
    static uint32_t seen[256]; static int ns;
    uint32_t h = 2166136261u;
    for (const char *q = name; *q; q++) { h ^= (unsigned char)*q; h *= 16777619u; }
    h ^= (uint32_t)(W.mapId * 131 + g_main.evId * 7919 + id); h *= 16777619u;
    for (int i = 0; i < ns; i++) if (seen[i] == h) return;
}

void pic_show(int id, const char *name, int origin, float x, float y, float sx, float sy, int opacity, int blend) {
    if (id < 1 || id > MAX_PIC) return;
    struct Pic *p = &P[id];
    memset(p, 0, sizeof *p);
    p->used = true; snprintf(p->name, sizeof p->name, "%s", name); p->origin = origin; p->blend = blend;
    pic_log_once(id, name);
    p->x = p->tx = x; p->y = p->ty = y; p->sx = p->tsx = sx; p->sy = p->tsy = sy; p->op = p->top = (float)opacity;
    tex_get("pictures", name);
}
void pic_move(int id, int origin, float x, float y, float sx, float sy, int opacity, int blend, int dur) {
    if (id < 1 || id > MAX_PIC || !P[id].used) return;
    struct Pic *p = &P[id];
    p->origin = origin; p->blend = blend; p->tx = x; p->ty = y; p->tsx = sx; p->tsy = sy; p->top = (float)opacity;
    p->frames = dur > 0 ? dur : 0;
    if (!p->frames) { p->x = x; p->y = y; p->sx = sx; p->sy = sy; p->op = (float)opacity; }
}
void pic_erase(int id) { if (id >= 1 && id <= MAX_PIC) P[id].used = false; }
int pic_wait_left(void) { int m = 0; for (int i = 1; i <= MAX_PIC; i++) if (P[i].used && P[i].frames > m) m = P[i].frames; return m; }
void pics_clear(void) { memset(P, 0, sizeof P); }

/* ============================================================ efectos */
int fx_alpha;
static float fa; static int ffr; static float fstep; static int ftarget;
static float tone[4], toneTo[4], toneStep[4]; static int toneFr;
static int shP, shS, shFr; static float shPh;

void fx_fade(int target, int frames) {
    ftarget = target;
    if (frames <= 0) { fa = (float)target; fx_alpha = target; ffr = 0; return; }
    ffr = frames; fstep = ((float)target - fa) / (float)frames;
}
bool fx_busy(void) { return ffr > 0; }
void fx_tone(int r, int g, int b, int gray, int frames) {
    int t[4] = { r, g, b, gray };
    for (int i = 0; i < 4; i++) { toneTo[i] = (float)t[i]; toneStep[i] = frames > 0 ? ((float)t[i] - tone[i]) / (float)frames : 0; if (frames <= 0) tone[i] = (float)t[i]; }
    toneFr = frames;
}
void fx_shake(int power, int speed, int frames) { shP = power; shS = speed; shFr = frames; shPh = 0; }
float fx_shake_x(void) { return shFr > 0 ? sinf(shPh) * (float)shP * 0.3125f * 1.6f : 0.0f; }
void fx_reset(void) { fa = 0; fx_alpha = 0; ffr = 0; memset(tone, 0, sizeof tone); toneFr = 0; shFr = 0; }

void ui_update(void) {
    choice_update();
    msg_update();
    if (M.active || C.active) s_idle = 0;
    else if (++s_idle == 8)
        for (int i = 1; i < MAX_BUST; i++) if (B[i].used && B[i].fromMsg && !B[i].dying) bust_clear(i, 8);
    for (int i = 1; i < MAX_BUST; i++) {
        struct Bust *b = &B[i];
        if (!b->used) continue;
        if (b->a < b->target) { b->a += b->step; if (b->a > b->target) b->a = b->target; }
        else if (b->a > b->target) { b->a -= b->step; if (b->a < b->target) b->a = b->target; }
        if (b->dying && b->a <= 0) b->used = false;
    }
    for (int i = 1; i <= MAX_PIC; i++) {
        struct Pic *p = &P[i];
        if (!p->used || p->frames <= 0) continue;
        float k = 1.0f / (float)p->frames;
        p->x += (p->tx - p->x) * k; p->y += (p->ty - p->y) * k; p->sx += (p->tsx - p->sx) * k; p->sy += (p->tsy - p->sy) * k; p->op += (p->top - p->op) * k;
        if (--p->frames == 0) { p->x = p->tx; p->y = p->ty; p->sx = p->tsx; p->sy = p->tsy; p->op = p->top; }
    }
    if (ffr > 0) { fa += fstep; if (--ffr == 0) fa = (float)ftarget; }
    fx_alpha = (int)(fa < 0 ? 0 : fa > 255 ? 255 : fa);
    if (toneFr > 0) { for (int i = 0; i < 4; i++) tone[i] += toneStep[i]; if (--toneFr == 0) for (int i = 0; i < 4; i++) tone[i] = toneTo[i]; }
    if (shFr > 0) { shPh += (float)shS * 0.35f; shFr--; }
}

/* La pantalla esta totalmente tapada: fundido a negro, tono negro o una imagen opaca a pantalla completa */
bool ui_blackout(void) {
    float avg = (tone[0] + tone[1] + tone[2]) / 3.0f;
    if (fx_alpha >= 250 || avg <= -250.0f) return true;
    for (int i = 1; i <= MAX_PIC; i++) {
        struct Pic *p = &P[i];
        if (!p->used || p->op < 250.0f || p->blend != 0) continue;
        Tex *t = tex_get("pictures", p->name);
        if (!t) continue;
        float w = (float)tex_w(t) * p->sx / 100.0f, h = (float)tex_h(t) * p->sy / 100.0f;
        float x = p->x * 0.3125f, y = p->y * 0.3125f + VY;
        if (p->origin == 1) { x -= w / 2; y -= h / 2; }
        if (x <= 1 && y <= VY + 1 && x + w >= SCR_W - 1 && y + h >= SCR_H - VY - 1) return true;
    }
    return false;
}
void ui_unblack(void) {
    fx_fade(0, 24);
    for (int i = 0; i < 4; i++) toneTo[i] = 0;
    fx_tone(0, 0, 0, 0, 12);
    for (int i = 1; i <= MAX_PIC; i++) {
        struct Pic *p = &P[i];
        if (!p->used || p->op < 250.0f || p->blend != 0) continue;
        Tex *t = tex_get("pictures", p->name);
        if (!t) continue;
        float w = (float)tex_w(t) * p->sx / 100.0f, h = (float)tex_h(t) * p->sy / 100.0f;
        float x = p->x * 0.3125f, y = p->y * 0.3125f + VY;
        if (p->origin == 1) { x -= w / 2; y -= h / 2; }
        if (x <= 1 && y <= VY + 1 && x + w >= SCR_W - 1 && y + h >= SCR_H - VY - 1) p->used = false;
    }
}

/* ============================================================ dibujo */
void ui_draw_pre(void) {
    gfx_depth(0);
    float avg = (tone[0] + tone[1] + tone[2]) / 3.0f;
    if (avg < -2) { int a = (int)(-avg); if (a > 255) a = 255; gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, a)); }
    else if (avg > 2) { int a = (int)avg; if (a > 255) a = 255; gfx_rect(0, 0, SCR_W, SCR_H, RGBA(255, 255, 255, a)); }
    gfx_depth(-2.0f);      /* imagenes del juego: detras de la pantalla */
    for (int i = 1; i <= MAX_PIC; i++) {
        struct Pic *p = &P[i];
        if (!p->used) continue;
        Tex *t = tex_get("pictures", p->name);
        if (!t) continue;
        float w = (float)tex_w(t) * p->sx / 100.0f, h = (float)tex_h(t) * p->sy / 100.0f;
        float x = p->x * 0.3125f, y = p->y * 0.3125f + VY;
        if (p->origin == 1) { x -= w / 2; y -= h / 2; }
        gfx_blend(p->blend);
        tex_draw_ex(t, x, y, w, h, (int)p->op, false);
    }
    gfx_blend(0);
    gfx_depth(0);
    if (fx_alpha > 0) gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, fx_alpha));
}

static void draw_text_shadow(void *h, float x, float y, uint32_t col) {
    gfx_text_draw(h, x + 1, y + 1, TS, RGBA(0, 0, 0, 255));
    gfx_text_draw(h, x, y, TS, col);
}

/* Opciones como en el juego original: tiras de papel centradas (clara = elegida, oscura = el resto),
   sobre la ventana de mensaje, con el texto centrado. La imagen (700x240 en el original) trae la tira
   clara en y 8..50 y la oscura en y 56..98, ambas de x 104 a 588; las medidas salen de la hoja del sistema. */
static bool draw_choice_strips(void) {
    Tex *st = tex_get("system", SYS_CHOICE);
    if (!st || tex_w(st) <= 0) return false;
    /* k = escala REAL de la textura respecto al original (700 px de ancho), sea cual sea la que uso
       convert_assets.py. El tamano en pantalla ya no depende de ella (antes la tira salia demasiado
       ancha/alta segun la escala de la textura): se fija en pixeles de la 3DS. */
    const float k = (float)tex_w(st) / 700.0f;
    const float SX = 104, SW = 484, SH = 43, SY_ON = 8, SY_OFF = 56, CAP = 44;
    const float DH = 17.0f, GAP = 3.0f, DCAP = 12.0f;
    float pitch = DH + GAP;
    float maxw = 0;
    for (int i = 0; i < C.n; i++) { float tw = gfx_text_w(C.s[i], TS); if (tw > maxw) maxw = tw; }
    float w = maxw + 44.0f; if (w < 150.0f) w = 150.0f; if (w > 300.0f) w = 300.0f;
    float h = (float)C.n * pitch - GAP;
    float top = VY, bot = SCR_H - VY;
    if (M.active && g_bottom_mode != 1) { if (M.pos == 0) top = M.y + M.h + 4; else bot = M.y - 4; }
    float y = top + (bot - top - h) / 2;
    if (y < 2) y = 2;
    float x = (float)(int)((SCR_W - w) / 2);
    for (int i = 0; i < C.n; i++) {
        bool on = (i == C.idx);
        float ry = (float)(int)(y + (float)i * pitch), sy = (on ? SY_ON : SY_OFF) * k;
        tex_blit(st, x, ry, DCAP, DH, SX * k, sy, CAP * k, SH * k, 255, 0);
        tex_blit(st, x + DCAP, ry, w - 2 * DCAP, DH, (SX + CAP) * k, sy, (SW - 2 * CAP) * k, SH * k, 255, 0);
        tex_blit(st, x + w - DCAP, ry, DCAP, DH, (SX + SW - CAP) * k, sy, CAP * k, SH * k, 255, 0);
        float tw = gfx_text_w(C.s[i], TS);
        float tx = (float)(int)(x + (w - tw) / 2), ty = ry + (DH - LH) / 2 - 1.0f;
        if (on) {      /* texto blanco con contorno oscuro sobre la tira clara */
            uint32_t ol = RGBA(40, 30, 25, 255);
            gfx_text_draw(C.h[i], tx - 1, ty, TS, ol); gfx_text_draw(C.h[i], tx + 1, ty, TS, ol);
            gfx_text_draw(C.h[i], tx, ty - 1, TS, ol); gfx_text_draw(C.h[i], tx, ty + 1, TS, ol);
            gfx_text_draw(C.h[i], tx, ty, TS, RGBA(255, 255, 255, 255));
        } else {
            gfx_text_draw(C.h[i], tx + 1, ty + 1, TS, RGBA(0, 0, 0, 255));
            gfx_text_draw(C.h[i], tx, ty, TS, RGBA(222, 214, 198, 255));
        }
    }
    return true;
}

int g_bottom_mode = 1;  /* 0 = rendimiento en la pantalla de abajo, 1 = cuadros de dialogo abajo (por defecto) */
static void draw_message(float x, float my) {
    {
        float op = M.frames < 6 ? (float)M.frames / 6.0f : 1.0f;
        const float w = 296;
        int al = (int)(235 * op);
        if (M.bg == 0) {      /* caja original (imagen del juego) estirada al tamano del texto */
            Tex *mb = tex_get("system", SYS_MSGBOX);
            if (mb) {
                const float sx0 = 74, sx1 = 316, sy0 = 93, sy1 = 139, cx = 12, cy = 9;
                float X[4] = { x, x + cx, x + w - cx, x + w }, Y[4] = { my, my + cy, my + M.h - cy, my + M.h };
                float SX[4] = { sx0, sx0 + cx, sx1 - cx, sx1 }, SY[4] = { sy0, sy0 + cy, sy1 - cy, sy1 };
                for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++)
                    tex_blit(mb, X[i], Y[j], X[i + 1] - X[i], Y[j + 1] - Y[j], SX[i], SY[j], SX[i + 1] - SX[i], SY[j + 1] - SY[j], (int)(255 * op), 0);
            } else {
                gfx_rect(x, my, w, M.h, RGBA(56, 56, 54, al));
                gfx_rect(x, my, w, 2, RGBA(104, 104, 98, al));
            }
        } else if (M.bg == 1) gfx_rect(x, my, w, M.h, RGBA(0, 0, 0, (int)(130 * op)));
        float tx = x + 14, room = w - 28;
        bool hasFace = M.face[0] && !strstr(M.face, "[BUST]");
        if (hasFace) {
            Tex *ft = tex_get("faces", M.face);
            if (ft) { int fw = tex_w(ft) / 4, fh = tex_h(ft) / 2; tex_draw_sub(ft, x + 8, my + 4, (M.faceIdx % 4) * fw, (M.faceIdx / 4) * fh, fw, fh, 255, false); }
            tx += 52; room -= 52;
        }
        float ty = my + 6;
        if (M.nameh) { draw_text_shadow(M.nameh, tx + (room - M.namew) / 2, ty, PAL[0]); ty += LH; }
        for (int i = 0; i < M.nL; i++) {
            Line *l = &M.L[i];
            float lx = tx;
            if (M.align == 1) lx = tx + (room - l->w) / 2; else if (M.align == 2) lx = tx + room - l->w;
            for (int k = 0; k < l->n; k++) { draw_text_shadow(l->r[k].h, lx, ty + (float)(i * LH), l->r[k].col); lx += l->r[k].w; }
        }
        if (!C.active && M.frames > 10) {      /* chevron de "continuar" (del Window.png) */
            Tex *sk = tex_get("system", SYS_WINDOW);
            int fr = (int)((g_frames / 8) % 4);
            if (sk) tex_blit(sk, x + w / 2 - 4, my + M.h + 1, 8, 8, (144.0f + (float)(fr % 2) * 24.0f) * 0.3125f, (96.0f + (float)(fr / 2) * 24.0f) * 0.3125f, 7.5f, 7.5f, 255, 0);
            else if (((g_frames / 24) & 1) == 0) { float cx = x + w / 2 - 5, cy = my + M.h + 3; for (int r = 0; r < 4; r++) { gfx_rect(cx + (float)r, cy + (float)r, 2, 2, PAL[0]); gfx_rect(cx + 8 - (float)r, cy + (float)r, 2, 2, PAL[0]); } }
        }
    }
}

void ui_draw_post(void) {
    gfx_depth(2.0f);      /* retratos, mensajes y opciones salen de la pantalla en 3D */
    for (int i = 1; i < MAX_BUST; i++) {
        struct Bust *b = &B[i];
        if (!b->used || b->a <= 0) continue;
        Tex *t = tex_get("faces", b->name);
        if (!t) continue;
        float w = (float)tex_w(t), h = (float)tex_h(t);
        float x = (i % 2 == 1) ? 0.0f : SCR_W - w;
        tex_draw_ex(t, x, SCR_H - h, w, h, (int)b->a, b->mirror);
    }
    if (M.active && g_bottom_mode != 1) draw_message(52, M.y);
    if (C.active && !draw_choice_strips()) {
        /* respaldo si falta la imagen de las tiras: panel azul de siempre */
        float w = C.w + 30, h = (float)(C.n * LH + 8);
        float x = SCR_W - 20 - w, y;
        if (M.active && g_bottom_mode != 1) y = M.pos == 2 ? M.y - h - 6 : M.y + M.h + 6;
        else y = (SCR_H - h) / 2;
        if (y < 2) y = 2;
        ui_panel(x, y, w, h);
        for (int i = 0; i < C.n; i++) {
            float ry = y + 4 + (float)(i * LH);
            if (i == C.idx) ui_hilite(x + 3, ry, w - 6, LH);
            draw_text_shadow(C.h[i], x + 14, ry + 1, PAL[0]);
        }
    }
}

static Tex *skin(void) { Tex *t = tex_get("system", SYS_WINDOW); tex_pin(t); return t; }

/* 9 trozos: ss = lado de la imagen origen (px reducidos), m = margen origen, md = margen destino */
static void nine(Tex *t, float sx, float sy, float ss, float m, float dx, float dy, float dw, float dh, float md, bool center, int alpha) {
    float X[4] = { dx, dx + md, dx + dw - md, dx + dw }, Y[4] = { dy, dy + md, dy + dh - md, dy + dh };
    float SX[4] = { sx, sx + m, sx + ss - m, sx + ss }, SY[4] = { sy, sy + m, sy + ss - m, sy + ss };
    for (int j = 0; j < 3; j++) for (int i = 0; i < 3; i++) {
        if (i == 1 && j == 1 && !center) continue;
        tex_blit(t, X[i], Y[j], X[i + 1] - X[i], Y[j + 1] - Y[j], SX[i], SY[j], SX[i + 1] - SX[i], SY[j + 1] - SY[j], alpha, 0);
    }
}

void ui_panel(float x, float y, float w, float h) {
    Tex *t = skin();
    if (t) {
        const float K = 0.3125f;
        tex_blit(t, x + 1, y + 1, w - 2, h - 2, 0, 0, 96 * K, 96 * K, 225, 0);
        nine(t, 96 * K, 0, 96 * K, 24 * K, x, y, w, h, 7, false, 255);
        return;
    }
    uint32_t bd = RGBA(196, 214, 232, 240);
    gfx_rect(x + 1, y + 1, w - 2, h - 2, RGBA(26, 36, 52, 238));
    gfx_rect(x + 2, y, w - 4, 1, bd); gfx_rect(x + 2, y + h - 1, w - 4, 1, bd);
    gfx_rect(x, y + 2, 1, h - 4, bd); gfx_rect(x + w - 1, y + 2, 1, h - 4, bd);
}
void ui_hilite(float x, float y, float w, float h) {
    Tex *t = skin();
    int al = 160 + (int)(75.0f * sinf((float)(g_frames % 56) * (6.2832f / 56.0f)));   /* se oscurece y aclara */
    if (t) { const float K = 0.3125f; nine(t, 96 * K, 96 * K, 48 * K, 8 * K, x, y, w, h, 2, true, al); return; }
    gfx_rect(x, y, w, h, RGBA(62, 150, 140, al));
}
void ui_icon(const char *hash, float x, float y) {
    Tex *t = tex_get("system", hash);
    if (t) tex_draw_ex(t, x, y, 11, 11, 255, false);
}

/* pantalla de abajo en modo "cuadros de dialogo" (320x240) */
bool ui_msg_waiting(void) { return M.active && !C.active; }
void ui_draw_bottom(void) {
    /* el fondo (CC, menus o negro) ya lo dibujo scene_render_bottom() */
    if (M.active) draw_message(12, (240.0f - M.h) / 2.0f);
}

int ui_pic_count(void) { int n = 0; for (int i = 1; i <= MAX_PIC; i++) if (P[i].used) n++; return n; }
