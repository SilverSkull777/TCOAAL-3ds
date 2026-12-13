// Sistemas añadidos en la v36: temporizador, oro/armas/armaduras, destello de pantalla, clima, animaciones de MV,
// guardar/reanudar BGM, nombres de personaje, inventario por personaje (plugin inv_*) y su bloque de guardado.
#include "tc.h"

int g_gold, g_steps, g_savecount;
int g_weapons[MAX_ITEMS], g_armors[MAX_ITEMS];
char g_inv_char[24];
int g_par_op = 255;
static bool s_ovlOk;       /* la partida ya tiene los interruptores de OrangeOverlay puestos */

/* ============================================================ nombres de personaje (comandos 320 y 324) */
static struct { bool set; char name[48]; } s_aname[16], s_anick[16];
const char *actor_name(int a) {
    if (a > 0 && a < 16 && s_aname[a].set) return s_aname[a].name;
    return jstr(jget(jat(DB_ACTORS, a), "name"), "");
}
void actor_set_name(int a, const char *n) { if (a > 0 && a < 16) { s_aname[a].set = true; snprintf(s_aname[a].name, sizeof s_aname[a].name, "%s", n ? n : ""); } }
void actor_set_nick(int a, const char *n) { if (a > 0 && a < 16) { s_anick[a].set = true; snprintf(s_anick[a].name, sizeof s_anick[a].name, "%s", n ? n : ""); } }

/* ============================================================ temporizador (comando 124) */
static bool s_tOn; static int s_tFr;
void timer_start(int frames) { s_tOn = true; s_tFr = frames > 0 ? frames : 0; }
void timer_stop(void) { s_tOn = false; }
bool timer_on(void) { return s_tOn; }
int timer_seconds(void) { return s_tFr / 60; }

/* ============================================================ destello de pantalla (comando 224) */
static float s_fl[4]; static int s_flFr;
void fx_flash(int r, int g, int b, int a, int frames) {
    s_fl[0] = (float)r; s_fl[1] = (float)g; s_fl[2] = (float)b; s_fl[3] = (float)a;
    s_flFr = frames > 0 ? frames : 1;
}

/* ============================================================ clima (comando 236), como Weather de MV */
#define MAX_DROP 100
typedef struct { float x, y; int op; } Drop;
static Drop s_drop[MAX_DROP];
static int s_wType; static float s_wPow, s_wTo; static int s_wFr;
void weather_set(int type, int power, int frames) {
    if (power < 0) power = 0;
    if (power > 9) power = 9;
    if (type == 0) power = 0;
    if (type != 0) s_wType = type;          /* al quitarlo se desvanece con el tipo que habia */
    s_wTo = (float)power; s_wFr = frames > 0 ? frames : 0;
    if (!s_wFr) { s_wPow = s_wTo; if (type == 0) s_wType = 0; }
}
static void drop_reset(Drop *d) {
    d->x = (float)(rand() % (SCR_W + 100)) - 50.0f;
    d->y = (float)(rand() % (SCR_H + 40)) - 20.0f;
    d->op = 160 + rand() % 60;
}
static void weather_update(void) {
    if (s_wFr > 0) { s_wPow += (s_wTo - s_wPow) / (float)s_wFr; if (--s_wFr == 0) { s_wPow = s_wTo; if (s_wPow <= 0) s_wType = 0; } }
    if (!s_wType) return;
    int n = (int)(s_wPow * 10.0f); if (n > MAX_DROP) n = MAX_DROP;
    /* velocidades de MV (6, 8 y 3 px por fotograma en 1280x720) pasadas a la pantalla de la 3DS, con su inclinacion */
    float rot = s_wType == 1 ? 3.14159265f / 16 : s_wType == 2 ? 3.14159265f / 8 : 3.14159265f / 16;
    float spd = (s_wType == 1 ? 6.0f : s_wType == 2 ? 8.0f : 3.0f) * OSC * 1.6f;
    int fade = s_wType == 1 ? 6 : s_wType == 2 ? 8 : 3;
    for (int i = 0; i < n; i++) {
        Drop *d = &s_drop[i];
        if (d->op < 40) { drop_reset(d); continue; }
        d->x -= spd * sinf(rot); d->y += spd * cosf(rot); d->op -= fade;
        if (d->y > SCR_H + 10 || d->x < -20) drop_reset(d);
    }
}
static void weather_draw(void) {
    if (!s_wType || s_wPow <= 0.01f) return;
    int dim = (int)(s_wPow * 6.0f);                       /* MV oscurece un poco la pantalla segun la fuerza */
    if (dim > 0) gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, dim));
    int n = (int)(s_wPow * 10.0f); if (n > MAX_DROP) n = MAX_DROP;
    for (int i = 0; i < n; i++) {
        const Drop *d = &s_drop[i];
        int a = d->op; if (a > 255) a = 255; if (a <= 0) continue;
        if (s_wType == 3) gfx_rect(d->x, d->y, 2, 2, RGBA(255, 255, 255, a));
        else {          /* gota inclinada: 3 trocitos desplazados (citro2d no inclina rectangulos) */
            float len = s_wType == 2 ? 10.0f : 6.0f, wd = s_wType == 2 ? 1.5f : 1.0f;
            for (int k = 0; k < 3; k++) gfx_rect(d->x + (float)k, d->y - len + (float)k * len / 3.0f, wd, len / 3.0f + 0.5f, RGBA(255, 255, 255, a * 3 / 4));
        }
    }
}

/* ============================================================ animaciones de MV (comando 212) */
#define MAX_ANIM 8
typedef struct { bool on; Chr *tgt; const JV *a; int t, frames; char n1[48], n2[48]; } Anim;
static Anim s_an[MAX_ANIM];
static int s_anMap;
static const int ANIM_RATE = 4;                   /* fotogramas por cuadro de animacion (Sprite_Animation de MV) */

static void anim_timing(Anim *an, int frame) {
    const JV *tm = jget(an->a, "timings");
    for (int i = 0; i < jlen(tm); i++) {
        const JV *t = jat(tm, i);
        if (jint(jget(t, "frame"), -1) != frame) continue;
        const JV *se = jget(t, "se");
        const char *nm = jstr(jget(se, "name"), "");
        if (nm[0]) audio_play(AK_SE, nm, jint(jget(se, "volume"), 90), jint(jget(se, "pitch"), 100), jint(jget(se, "pan"), 0));
        int scope = jint(jget(t, "flashScope"), 0), dur = jint(jget(t, "flashDuration"), 0) * ANIM_RATE;
        const JV *c = jget(t, "flashColor");
        int r = jint(jat(c, 0), 255), g = jint(jat(c, 1), 255), b = jint(jat(c, 2), 255), al = jint(jat(c, 3), 255);
        if (scope == 1 && an->tgt) { an->tgt->flashC = RGBA(r, g, b, al); an->tgt->flashT = an->tgt->flashD = dur > 0 ? dur : 1; }
        else if (scope == 2) fx_flash(r, g, b, al, dur);
        else if (scope == 3 && an->tgt) an->tgt->hideT = dur;
    }
}
void anim_start(Chr *target, int animId) {
    const JV *db = db_lazy(&DB_ANIMS, "Animations.json");
    const JV *a = jat(db, animId);
    if (!a || a->t != J_OBJ) { static int warned; if (warned < 6) { warned++; logf_("ANIMACION: no existe la %d", animId); } return; }
    int slot = -1;
    for (int i = 0; i < MAX_ANIM; i++) if (!s_an[i].on) { slot = i; break; }
    if (slot < 0) slot = 0;
    Anim *an = &s_an[slot];
    memset(an, 0, sizeof *an);
    an->on = true; an->tgt = target; an->a = a; an->t = 0;
    an->frames = jlen(jget(a, "frames"));
    snprintf(an->n1, sizeof an->n1, "%s", jstr(jget(a, "animation1Name"), ""));
    snprintf(an->n2, sizeof an->n2, "%s", jstr(jget(a, "animation2Name"), ""));
    if (an->n1[0]) tex_get("animations", an->n1);
    if (an->n2[0]) tex_get("animations", an->n2);
    s_anMap = W.mapId;
    anim_timing(an, 0);
}
bool anim_playing(const Chr *target) {
    for (int i = 0; i < MAX_ANIM; i++) if (s_an[i].on && s_an[i].tgt == target) return true;
    return false;
}
static void anim_update(void) {
    if (s_anMap != W.mapId) { for (int i = 0; i < MAX_ANIM; i++) s_an[i].on = false; s_anMap = W.mapId; }
    for (int i = 0; i < MAX_ANIM; i++) {
        Anim *an = &s_an[i];
        if (!an->on) continue;
        an->t++;
        if (an->t % ANIM_RATE == 0) {
            int f = an->t / ANIM_RATE;
            if (f >= an->frames) { an->on = false; continue; }
            anim_timing(an, f);
        }
    }
}
/* alto del cuadro del personaje (para colocar la animacion en la cabeza / centro / pies) */
static float chr_frame_h(const Chr *c) {
    if (!c || !c->name[0]) return (float)TILE;
    Tex *t = tex_get("characters", c->name);
    if (!t) return (float)TILE;
    bool single = false;
    for (const char *q = c->name; *q == '!' || *q == '$'; q++) if (*q == '$') single = true;
    return single ? tex_h(t) / 4.0f : tex_h(t) / 8.0f;
}
void anim_draw(float ox, float oy) {
    for (int i = 0; i < MAX_ANIM; i++) {
        Anim *an = &s_an[i];
        if (!an->on) continue;
        int f = an->t / ANIM_RATE;
        const JV *fr = jat(jget(an->a, "frames"), f);
        if (!fr) continue;
        int pos = jint(jget(an->a, "position"), 1);
        float bx, by;
        if (pos == 3 || !an->tgt) { bx = SCR_W / 2.0f; by = SCR_H / 2.0f; }
        else {
            Chr *c = an->tgt;
            float fh = chr_frame_h(c);
            bx = c->rx * TILE + TILE / 2.0f + ox;
            float feet = c->ry * TILE + TILE - 2.0f + oy;
            by = pos == 0 ? feet - fh : pos == 1 ? feet - fh / 2.0f : feet;
        }
        for (int k = 0; k < jlen(fr); k++) {
            const JV *cell = jat(fr, k);
            int pat = jint(jat(cell, 0), -1);
            if (pat < 0) continue;
            Tex *t = tex_get("animations", pat < 100 ? an->n1 : an->n2);
            if (!t) continue;
            pat %= 100;
            float cw = tex_w(t) / 5.0f;                       /* hoja de 5 columnas de 192x192 (original) */
            float sx = (float)(pat % 5) * cw, sy = (float)(pat / 5) * cw;
            if (sy + cw > tex_h(t) + 0.5f) continue;
            float sc = (float)jint(jat(cell, 3), 100) / 100.0f;
            float dw = 192.0f * OSC * sc;
            float ang = (float)jint(jat(cell, 4), 0) * 3.14159265f / 180.0f;
            bool mir = jint(jat(cell, 5), 0) != 0;
            int op = jint(jat(cell, 6), 255), bl = jint(jat(cell, 7), 0);
            float px = bx + (float)jint(jat(cell, 1), 0) * OSC, py = by + (float)jint(jat(cell, 2), 0) * OSC;
            gfx_blend(bl);
            tex_draw_xf(t, px, py, dw / 2, dw / 2, dw, dw, sx, sy, cw, cw, ang, op, mir, 0);
        }
    }
    gfx_blend(0);
}

/* ============================================================ BGM guardada (243 / 244) */
static AudioMem s_bgm; static bool s_bgmSaved;
void bgm_save(void) { s_bgmSaved = audio_current(AK_BGM, &s_bgm); if (!s_bgmSaved) memset(&s_bgm, 0, sizeof s_bgm); s_bgmSaved = true; }
void bgm_resume(void) {
    if (!s_bgmSaved) return;
    if (s_bgm.name[0]) audio_play_at(AK_BGM, &s_bgm); else audio_stop(AK_BGM);
}

/* ============================================================ por fotograma */
void extra_reset(void) {
    g_gold = 0; g_steps = 0; g_savecount = 0;
    memset(g_weapons, 0, sizeof g_weapons); memset(g_armors, 0, sizeof g_armors);
    g_inv_char[0] = 0;
    memset(s_aname, 0, sizeof s_aname); memset(s_anick, 0, sizeof s_anick);
    s_tOn = false; s_tFr = 0; s_flFr = 0;
    s_wType = 0; s_wPow = s_wTo = 0; s_wFr = 0;
    memset(s_an, 0, sizeof s_an);
    s_bgmSaved = false; memset(&s_bgm, 0, sizeof s_bgm);
    W.folHide = false;
    s_ovlOk = false; g_par_op = 255;
}

void overlay_quick_start(void) {
    for (int i = 1; i <= 4; i++) g_sw[i] = 1;
    s_ovlOk = true; g_par_op = 255; g_refresh = 1;
}

void extra_update(void) {
    if (g_scene != SC_MAP) return;
    if (g_sw[OVL_SW_PAR]) { g_par_op += 10; if (g_par_op > 255) g_par_op = 255; }      /* como updateLayer de OrangeOverlay */
    else { g_par_op -= 10; if (g_par_op < 0) g_par_op = 0; }
    if (s_tOn && s_tFr > 0) s_tFr--;
    if (s_flFr > 0) { s_fl[3] *= (float)(s_flFr - 1) / (float)s_flFr; s_flFr--; }
    weather_update();
    anim_update();
    if (W.loaded) {
        for (int i = 0; i <= W.evMax; i++) {
            Chr *c = i == 0 ? &W.pl : &W.ev[i];
            if (c->flashT > 0) c->flashT--;
            if (c->hideT > 0) c->hideT--;
        }
    }
}

void extra_draw_lower(void) { if (g_scene == SC_MAP || g_scene == SC_MENU) weather_draw(); }
void extra_draw_upper(void) {
    if (s_tOn && g_scene == SC_MAP) {
        int s = s_tFr / 60; char b[16]; snprintf(b, sizeof b, "%02d:%02d", (s / 60) % 100, s % 60);
        float w = gfx_text_w(b, 0.7f);
        gfx_text(SCR_W - w - 8, 6, 0.7f, RGBA(255, 255, 255, 255), b);
    }
    if (s_flFr > 0 && s_fl[3] > 1.0f) {
        int a = (int)s_fl[3]; if (a > 255) a = 255;
        gfx_rect(0, 0, SCR_W, SCR_H, RGBA((int)s_fl[0], (int)s_fl[1], (int)s_fl[2], a));
    }
}

/* ============================================================ guardado: bloque "EXT2" (tamaño + datos) */
typedef struct { uint8_t *b; size_t n, cap; } Buf;
static void bw(Buf *o, const void *p, size_t n) {
    if (o->n + n > o->cap) { size_t c = o->cap ? o->cap * 2 : 1024; while (c < o->n + n) c *= 2; uint8_t *nb = realloc(o->b, c); if (!nb) return; o->b = nb; o->cap = c; }
    memcpy(o->b + o->n, p, n); o->n += n;
}
static void bi(Buf *o, int32_t v) { bw(o, &v, 4); }
static void bs(Buf *o, const char *s, int len) { char t[64]; memset(t, 0, sizeof t); snprintf(t, sizeof t, "%s", s ? s : ""); bw(o, t, (size_t)len); }
static void bmem(Buf *o, const AudioMem *m) { bs(o, m->name, 64); bi(o, m->vol); bi(o, m->pitch); bi(o, m->pan); bw(o, &m->pos, 8); }

static AudioMem s_curBgm, s_curBgs; static bool s_haveCur;

void extra_save(FILE *f) {
    Buf o = { 0 };
    bi(&o, 2);                                    /* version del bloque (2: interruptores de OrangeOverlay correctos) */
    bi(&o, g_gold); bi(&o, g_steps); bi(&o, g_savecount);
    bi(&o, s_tOn); bi(&o, s_tFr);
    bi(&o, g_save_disabled); bi(&o, g_menu_disabled); bi(&o, W.folHide);
    bs(&o, g_inv_char, 24);
    bi(&o, s_wType); bi(&o, (int32_t)(s_wTo + 0.5f));
    int nw = 0, na = 0; for (int i = 0; i < MAX_ITEMS; i++) { if (g_weapons[i] > 0) nw++; if (g_armors[i] > 0) na++; }
    bi(&o, nw); for (int i = 0; i < MAX_ITEMS; i++) if (g_weapons[i] > 0) { bi(&o, i); bi(&o, g_weapons[i]); }
    bi(&o, na); for (int i = 0; i < MAX_ITEMS; i++) if (g_armors[i] > 0) { bi(&o, i); bi(&o, g_armors[i]); }
    for (int i = 0; i < 16; i++) { bi(&o, s_aname[i].set); bs(&o, s_aname[i].name, 48); bi(&o, s_anick[i].set); bs(&o, s_anick[i].name, 48); }
    bi(&o, s_bgmSaved); bmem(&o, &s_bgm);
    AudioMem m; memset(&m, 0, sizeof m); audio_current(AK_BGM, &m); bmem(&o, &m);
    memset(&m, 0, sizeof m); audio_current(AK_BGS, &m); bmem(&o, &m);
    uint32_t len = (uint32_t)o.n;
    fwrite("EXT2", 1, 4, f); fwrite(&len, 4, 1, f); if (o.b) fwrite(o.b, 1, o.n, f);
    free(o.b);
}

typedef struct { const uint8_t *p; size_t n, i; bool ok; } Rd;
static void rr(Rd *r, void *d, size_t n) { if (r->i + n > r->n) { r->ok = false; memset(d, 0, n); return; } memcpy(d, r->p + r->i, n); r->i += n; }
static int32_t ri(Rd *r) { int32_t v = 0; rr(r, &v, 4); return v; }
static void rs(Rd *r, char *d, int len, int cap) {
    char t[64] = { 0 };
    if (len > 64) len = 64;
    rr(r, t, (size_t)len);
    size_t l = strnlen(t, (size_t)len); if (l >= (size_t)cap) l = (size_t)cap - 1;
    memcpy(d, t, l); d[l] = 0;
}
static void rmem(Rd *r, AudioMem *m) { rs(r, m->name, 64, sizeof m->name); m->vol = ri(r); m->pitch = ri(r); m->pan = ri(r); rr(r, &m->pos, 8); }

bool extra_load_block(FILE *f, const char tag[4]) {
    if (memcmp(tag, "EXT2", 4) != 0) return false;
    uint32_t len = 0;
    if (fread(&len, 4, 1, f) != 1 || len > 1u << 20) return true;
    uint8_t *b = malloc(len ? len : 1);
    if (!b) return true;
    if (fread(b, 1, len, f) != len) { free(b); return true; }
    Rd r = { b, len, 0, true };
    int ver = ri(&r);
    s_ovlOk = ver >= 2;
    g_gold = ri(&r); g_steps = ri(&r); g_savecount = ri(&r);
    s_tOn = ri(&r) != 0; s_tFr = ri(&r);
    g_save_disabled = ri(&r) != 0; g_menu_disabled = ri(&r) != 0;
    bool fh = ri(&r) != 0;
    rs(&r, g_inv_char, 24, sizeof g_inv_char);
    int wt = ri(&r), wp = ri(&r);
    int nw = ri(&r); for (int i = 0; i < nw && r.ok; i++) { int id = ri(&r), v = ri(&r); if (id > 0 && id < MAX_ITEMS) g_weapons[id] = v; }
    int na = ri(&r); for (int i = 0; i < na && r.ok; i++) { int id = ri(&r), v = ri(&r); if (id > 0 && id < MAX_ITEMS) g_armors[id] = v; }
    for (int i = 0; i < 16; i++) { s_aname[i].set = ri(&r) != 0; rs(&r, s_aname[i].name, 48, 48); s_anick[i].set = ri(&r) != 0; rs(&r, s_anick[i].name, 48, 48); }
    s_bgmSaved = ri(&r) != 0; rmem(&r, &s_bgm);
    rmem(&r, &s_curBgm); rmem(&r, &s_curBgs);
    s_haveCur = r.ok;
    if (!r.ok) logf_("PARTIDA: bloque EXT2 incompleto (se carga lo que hay)");
    W.folHide = fh;
    weather_set(wt, wp, 0);
    free(b);
    return true;
}

/* tras world_set_start: la musica que sonaba al guardar, por donde iba (como MV) */
void extra_after_load(void) {
    /* partidas de versiones que no hacian el "Quick Start" de OrangeOverlay: los interruptores 1-4 nunca se encendieron.
       Se encienden ahora (el motor viejo dibujaba la capa siempre, asi que no cambia nada de lo que se veia). */
    if (!s_ovlOk) overlay_quick_start();
    g_par_op = g_sw[OVL_SW_PAR] ? 255 : 0;
    if (!s_haveCur) return;
    s_haveCur = false;
    if (s_curBgm.name[0]) audio_play_at(AK_BGM, &s_curBgm);
    if (s_curBgs.name[0]) audio_play_at(AK_BGS, &s_curBgs);
}

/* ============================================================ etiquetas globales: plugin "global tag <nombre>" y script globalTag('<nombre>')
   Salen en el log de la v35 (mapa 53) y no estan en ningun plugin de plugins.js: son codigo propio del juego, que no tengo. Hipotesis
   (la mas simple con esos nombres): el comando marca la etiqueta y el script pregunta si esta marcada; se guardan en
   globaltags.txt para que valgan entre partidas, como dice "global". Si el juego hace otra cosa, el Dev log lo dira. */
#define MAX_GTAG 64
static char s_gt[MAX_GTAG][32]; static int s_ngt; static bool s_gtLoaded;
static void gtag_load(void) {
    if (s_gtLoaded) return;
    s_gtLoaded = true;
    FILE *f = fopen(ROOT "globaltags.txt", "r");
    if (!f) return;
    char l[64];
    while (s_ngt < MAX_GTAG && fgets(l, sizeof l, f)) { l[strcspn(l, "\r\n")] = 0; if (l[0]) snprintf(s_gt[s_ngt++], sizeof s_gt[0], "%.31s", l); }
    fclose(f);
}
bool gtag_has(const char *n) { gtag_load(); for (int i = 0; i < s_ngt; i++) if (!strcmp(s_gt[i], n)) return true; return false; }
void gtag_set(const char *n) {
    gtag_load();
    if (!n || !n[0] || gtag_has(n) || s_ngt >= MAX_GTAG) return;
    snprintf(s_gt[s_ngt++], sizeof s_gt[0], "%.31s", n);
    FILE *f = fopen(ROOT "globaltags.txt", "a");
    if (f) { fprintf(f, "%s\n", s_gt[s_ngt - 1]); fclose(f); }
    devlog("ETIQUETA GLOBAL: \"%s\" marcada", n);
}
