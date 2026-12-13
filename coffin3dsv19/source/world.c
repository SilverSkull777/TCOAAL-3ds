// Mundo: mapas, personajes, colisiones, eventos, camara, transferencias
#include "tc.h"

World W;
int g_ce_req;
typedef struct { uint8_t f; int sw1, sw2, var, varv, ch, item, actor; } PageC;
static PageC *s_pc[MAX_EV];
static int s_lastx, s_lasty;
static void build_pagec(int id, const JV *e);
static int s_lockev;               /* evento bloqueado por la conversacion */
static int s_lockdir;
static Interp *s_ce;               /* interpretes de eventos comunes en paralelo */
static int s_nce;

static int ddx(int d) { return d == 4 ? -1 : d == 6 ? 1 : 0; }
static int ddy(int d) { return d == 2 ? 1 : d == 8 ? -1 : 0; }
static int rev(int d) { return 10 - d; }

bool chr_moving(const Chr *c) { return c->rx != (float)c->x || c->ry != (float)c->y; }
bool start_pending(void) { return g_start_req != 0; }

Chr *chr_get(int id, const Interp *in) {
    if (id < 0) return &W.pl;
    if (id == 0) { if (!in || in->evId <= 0 || in->evId >= MAX_EV) return NULL; return W.ev[in->evId].active ? &W.ev[in->evId] : NULL; }
    if (id >= MAX_EV) return NULL;
    return W.ev[id].active ? &W.ev[id] : NULL;
}

/* ------------------------------------------------------------ carga */
static void parse_note(const char *note, const char *tag, char *dst, int cap) {
    dst[0] = 0;
    const char *p = note ? strstr(note, tag) : NULL;
    if (!p) return;
    p += strlen(tag);
    int n = 0;
    while (*p && *p != '>' && n < cap - 1) dst[n++] = *p++;
    dst[n] = 0;
}

void world_free(void) {
    if (!W.loaded) return;
    /* Se conservan 4 mapas anteriores: un evento puede seguir ejecutando su lista (que vive en el JSON del mapa
       viejo) despues de varias transferencias seguidas; con solo 2 se liberaba la lista en uso. */
    if (W.nretired == 4) { arena_free(&W.retired[0]); for (int i = 0; i < 3; i++) W.retired[i] = W.retired[i + 1]; W.nretired = 3; }
    W.retired[W.nretired++] = W.arena;
    W.arena.head = NULL;
    free(W.region); W.region = NULL;
    W.loaded = false;
}

static void setup_event_chr(Chr *c, const JV *e) {
    memset(c, 0, sizeof *c);
    c->active = true;
    c->id = jint(jget(e, "id"), 0);
    c->ev = e;
    c->x = jint(jget(e, "x"), 0); c->y = jint(jget(e, "y"), 0);
    c->rx = (float)c->x; c->ry = (float)c->y;
    c->dir = 2; c->speed = 3; c->freq = 3; c->pageIdx = -2; c->trigger = -1;
    c->opacity = 255; c->through = true;
}

bool world_load(int mapId) {
    char path[160];
    snprintf(path, sizeof path, ROOT "data/Map%03d.json", mapId);
    size_t n = 0;
    char *b = read_file(path, &n);
    if (!b) { logf_("MAPA: no se pudo leer %s", path); return false; }
    Arena na = { NULL };
    const JV *m = json_parse(&na, b, n);
    free(b);
    if (!m) { logf_("MAPA: JSON invalido %s", path); arena_free(&na); return false; }
    world_free();
    free(W.par_i);
    W.arena = na; W.map = m; W.mapId = mapId;
    W.w = jint(jget(m, "width"), 27); W.h = jint(jget(m, "height"), 15);
    W.mapW_px = W.w * TILE; W.mapH_px = W.h * TILE;
    W.region = (uint8_t *)calloc((size_t)W.w * W.h, 1);
    const JV *data = jget(m, "data");
    int cells = W.w * W.h;
    if (data && jlen(data) >= cells * 6)
        for (int i = 0; i < cells; i++) W.region[i] = (uint8_t)jint(jat(data, cells * 5 + i), 0);
    const char *note = jstr(jget(m, "note"), "");
    parse_note(note, "<ground:", W.ground, sizeof W.ground);
    parse_note(note, "<par:", W.par, sizeof W.par);
    snprintf(W.mvpar, sizeof W.mvpar, "%s", jstr(jget(m, "parallaxName"), ""));
    W.scx = W.scy = 0; W.scRest = 0;
    if (W.ground[0]) tex_get("parallaxes", W.ground);
    if (W.par[0]) tex_get("parallaxes", W.par);
    memset(W.ev, 0, sizeof W.ev);
    for (int i = 0; i < MAX_EV; i++) { free(s_pc[i]); s_pc[i] = NULL; }
    W.par_i = (Interp *)calloc(MAX_EV, sizeof(Interp));
    const JV *evs = jget(m, "events");
    W.evMax = 0;
    for (int i = 0; i < jlen(evs); i++) {
        const JV *e = jat(evs, i);
        if (!e || e->t != J_OBJ) continue;
        int id = jint(jget(e, "id"), 0);
        if (id <= 0 || id >= MAX_EV) continue;
        setup_event_chr(&W.ev[id], e);
        build_pagec(id, e);
        if (id > W.evMax) W.evMax = id;
    }
    W.loaded = true;
    s_lockev = 0;
    audio_stop(AK_SE);
    const JV *bgm = jget(m, "bgm");
    if (jbool(jget(m, "autoplayBgm"), false) && jstr(jget(bgm, "name"), "")[0])
        audio_play(AK_BGM, jstr(jget(bgm, "name"), ""), jint(jget(bgm, "volume"), 90), jint(jget(bgm, "pitch"), 100), 0);
    const JV *bgs = jget(m, "bgs");
    if (jbool(jget(m, "autoplayBgs"), false) && jstr(jget(bgs, "name"), "")[0])
        audio_play(AK_BGS, jstr(jget(bgs, "name"), ""), jint(jget(bgs, "volume"), 90), jint(jget(bgs, "pitch"), 100), 0);
    g_refresh = 1;
    return true;
}

/* ------------------------------------------------------------ paginas */
static void build_pagec(int id, const JV *e) {
    const JV *pages = jget(e, "pages");
    int n = jlen(pages);
    free(s_pc[id]); s_pc[id] = n ? (PageC *)calloc((size_t)n, sizeof(PageC)) : NULL;
    for (int k = 0; k < n; k++) {
        const JV *c = jget(jat(pages, k), "conditions");
        PageC *p = &s_pc[id][k];
        if (jbool(jget(c, "switch1Valid"), false)) { p->f |= 1; p->sw1 = jint(jget(c, "switch1Id"), 0); }
        if (jbool(jget(c, "switch2Valid"), false)) { p->f |= 2; p->sw2 = jint(jget(c, "switch2Id"), 0); }
        if (jbool(jget(c, "variableValid"), false)) { p->f |= 4; p->var = jint(jget(c, "variableId"), 0); p->varv = jint(jget(c, "variableValue"), 0); }
        if (jbool(jget(c, "selfSwitchValid"), false)) { p->f |= 8; p->ch = jstr(jget(c, "selfSwitchCh"), "A")[0] - 'A' + 1; }
        if (jbool(jget(c, "itemValid"), false)) { p->f |= 16; p->item = jint(jget(c, "itemId"), 0); }
        if (jbool(jget(c, "actorValid"), false)) { p->f |= 32; p->actor = jint(jget(c, "actorId"), 0); }
    }
}

static bool page_ok(int evId, int k) {
    const PageC *p = &s_pc[evId][k];
    if ((p->f & 1) && !(p->sw1 > 0 && p->sw1 < MAX_SW && g_sw[p->sw1])) return false;
    if ((p->f & 2) && !(p->sw2 > 0 && p->sw2 < MAX_SW && g_sw[p->sw2])) return false;
    if ((p->f & 4) && !(p->var >= 0 && p->var < MAX_VAR && g_var[p->var] >= p->varv)) return false;
    if ((p->f & 8) && !ss_get(W.mapId, evId, p->ch)) return false;
    if ((p->f & 16) && !(p->item >= 0 && p->item < MAX_ITEMS && g_items[p->item] > 0)) return false;
    if ((p->f & 32) && !party_has(p->actor)) return false;
    return true;
}

static void apply_route(Route *r, const JV *mr, bool active) {
    r->list = jget(mr, "list"); r->repeat = jbool(jget(mr, "repeat"), true); r->skip = jbool(jget(mr, "skippable"), false);
    r->idx = 0; r->waitCount = 0; r->active = active; r->retry = 0; r->age = 0;
}

static void apply_page(Chr *c, const JV *pg, int pidx) {
    c->pageIdx = pidx;
    if (!pg) {
        c->list = NULL; c->name[0] = 0; c->through = true; c->trigger = -1; c->moveType = 0; c->prio = 0;
        c->page.active = false; c->walkAnim = c->stepAnim = false;
        return;
    }
    const JV *im = jget(pg, "image");
    const char *nm = jstr(jget(im, "characterName"), "");
    snprintf(c->name, sizeof c->name, "%s", jint(jget(im, "tileId"), 0) > 0 ? "" : nm);
    c->index = jint(jget(im, "characterIndex"), 0);
    c->dir = jint(jget(im, "direction"), 2);
    c->pattern = c->origPattern = jint(jget(im, "pattern"), 1);
    c->list = jget(pg, "list");
    c->prio = jint(jget(pg, "priorityType"), 1);
    c->trigger = jint(jget(pg, "trigger"), 0);
    c->moveType = jint(jget(pg, "moveType"), 0);
    c->speed = jint(jget(pg, "moveSpeed"), 3);
    c->freq = jint(jget(pg, "moveFrequency"), 3);
    c->walkAnim = jbool(jget(pg, "walkAnime"), true);
    c->stepAnim = jbool(jget(pg, "stepAnime"), false);
    c->dirFix = jbool(jget(pg, "directionFix"), false);
    c->through = jbool(jget(pg, "through"), false);
    apply_route(&c->page, jget(pg, "moveRoute"), c->moveType == 3);
    c->animCount = 0; c->stopCount = 0;
}

void world_refresh(void) {
    g_refresh = 0;
    for (int i = 1; i <= W.evMax; i++) {
        Chr *c = &W.ev[i];
        if (!c->active) continue;
        int np = -1;
        if (!c->erased) {
            int n = jlen(jget(c->ev, "pages"));
            for (int k = n - 1; k >= 0; k--) if (s_pc[i] && page_ok(i, k)) { np = k; break; }
        }
        if (np != c->pageIdx) {
            W.par_i[i].running = false;
            apply_page(c, np >= 0 ? jat(jget(c->ev, "pages"), np) : NULL, np);
        }
    }
}

/* ------------------------------------------------------------ colisiones */
static bool passable(const Chr *c, int x, int y, int d) {
    int nx = x + ddx(d), ny = y + ddy(d);
    if (nx < 0 || ny < 0 || nx >= W.w || ny >= W.h) return false;
    if (c->through) return true;
    int reg = W.region[ny * W.w + nx];
    if (c->isPlayer) { if (reg == 2 || reg == 4) return false; }
    else { if (reg == 2 || reg == 3) return false; }
    for (int i = 1; i <= W.evMax; i++) {
        const Chr *e = &W.ev[i];
        if (e == c || !e->active || e->erased || e->through || e->prio != 1) continue;
        if (e->x == nx && e->y == ny) return false;
    }
    if (!c->isPlayer && !W.pl.through && W.pl.x == nx && W.pl.y == ny && c->prio == 1) return false;
    if (!c->isPlayer && c->prio == 1 && c != &W.pl && c->id < 1000)
        for (int i = 0; i < W.nfol; i++) { const Chr *f = &W.fol[i]; if (f->active && !f->transparent && f->x == nx && f->y == ny) return false; }
    return true;
}

static bool start_map_event(int x, int y, int mask, bool normal);
static void event_start(Chr *e);

/* Dev log: por que el jugador no puede dar este paso (una vez por casilla/direccion, o cada 2 s si sigue empujando) */
static void block_report(const Chr *c, int d, bool started) {
    static int lx = -1, ly = -1, ld = 0; static uint32_t lf;
    if (c->x == lx && c->y == ly && d == ld && g_frames - lf < 120) return;
    lx = c->x; ly = c->y; ld = d; lf = g_frames;
    int nx = c->x + ddx(d), ny = c->y + ddy(d);
    if (nx < 0 || ny < 0 || nx >= W.w || ny >= W.h) { devlog("BLOQUEO: jugador (%d,%d) dir %d -> fuera del mapa (%dx%d)", c->x, c->y, d, W.w, W.h); return; }
    int reg = W.region[ny * W.w + nx];
    if (reg == 2 || reg == 4) devlog("BLOQUEO: jugador (%d,%d) dir %d -> casilla (%d,%d) tiene region %d (YEP_RegionRestrictions bloquea 2 y 4)", c->x, c->y, d, nx, ny, reg);
    int n = 0;
    for (int i = 1; i <= W.evMax; i++) {
        const Chr *e = &W.ev[i];
        if (!e->active || e->x != nx || e->y != ny) continue;
        n++;
        devlog("BLOQUEO: en (%d,%d) esta el evento %d: borrado %d, atraviesa %d, prioridad %d, disparador %d, comandos %d, imagen \"%s\"%s",
               nx, ny, i, e->erased, e->through, e->prio, e->trigger, e->list ? jlen(e->list) : 0, e->name, started ? " [se ha iniciado]" : "");
    }
    if (!n && reg != 2 && reg != 4) devlog("BLOQUEO: jugador (%d,%d) dir %d -> (%d,%d) sin region ni eventos (region %d); no deberia bloquear", c->x, c->y, d, nx, ny, reg);
}

static bool chr_step(Chr *c, int d) {
    if (!c->dirFix) c->dir = d;
    if (passable(c, c->x, c->y, d)) {
        c->x += ddx(d); c->y += ddy(d); c->stopCount = 0;
        return true;
    }
    if (!c->isPlayer) {
        if (c->trigger == 2 && c->prio == 1 && !g_main.running && W.pl.x == c->x + ddx(d) && W.pl.y == c->y + ddy(d)) event_start(c);
    } else {
        bool started = start_map_event(c->x + ddx(d), c->y + ddy(d), 6, true);     /* toque de jugador / evento */
        if (g_devlog) block_report(c, d, started);
    }
    return false;
}

static void turn_toward(Chr *c, int tx, int ty) {
    int sx = c->x - tx, sy = c->y - ty;
    if (sx == 0 && sy == 0) return;
    if (abs(sx) > abs(sy)) c->dir = sx > 0 ? 4 : 6; else c->dir = sy > 0 ? 8 : 2;
}
static void turn_away(Chr *c, int tx, int ty) {      /* como MV: si esta encima, no cambia de direccion */
    int sx = c->x - tx, sy = c->y - ty;
    if (sx == 0 && sy == 0) return;
    if (abs(sx) > abs(sy)) c->dir = sx > 0 ? 6 : 4; else c->dir = sy > 0 ? 2 : 8;
}
static void move_toward(Chr *c, int tx, int ty) {
    int sx = c->x - tx, sy = c->y - ty;
    if (sx == 0 && sy == 0) return;
    if (abs(sx) > abs(sy)) { int ox = c->x; chr_step(c, sx > 0 ? 4 : 6); if (c->x == ox && sy != 0) chr_step(c, sy > 0 ? 8 : 2); }
    else { int oy = c->y; chr_step(c, sy > 0 ? 8 : 2); if (c->y == oy && sx != 0) chr_step(c, sx > 0 ? 4 : 6); }
}
static void move_away(Chr *c, int tx, int ty) {
    int sx = c->x - tx, sy = c->y - ty;
    if (abs(sx) > abs(sy)) chr_step(c, sx > 0 ? 6 : 4); else chr_step(c, sy > 0 ? 2 : 8);
}

/* ------------------------------------------------------------ rutas */
void chr_start_move(Chr *c, const JV *route) {
    apply_route(&c->forced, route, true);
}
bool chr_move_straight(Chr *c, int d) { if (!c || chr_moving(c)) return false; return chr_step(c, d); }
void chr_turn_player(Chr *c, bool away) { if (!c || c->dirFix) return; if (away) turn_away(c, W.pl.x, W.pl.y); else turn_toward(c, W.pl.x, W.pl.y); }

/* ------------------------------------------------------------ casillas del mapa (comando 285, scripts) */
int map_tile_id(int x, int y, int layer) {
    if (!W.loaded || x < 0 || y < 0 || x >= W.w || y >= W.h || layer < 0 || layer > 5) return 0;
    const JV *data = jget(W.map, "data");
    return jint(jat(data, (layer * W.h + y) * W.w + x), 0);
}
int map_terrain_tag(int x, int y) {
    const JV *ts = jat(db_lazy(&DB_TILESETS, "Tilesets.json"), jint(jget(W.map, "tilesetId"), 0));
    const JV *fl = jget(ts, "flags");
    if (!fl) return 0;
    for (int l = 3; l >= 0; l--) { int t = map_tile_id(x, y, l); if (t <= 0) continue; int tag = (jint(jat(fl, t), 0) >> 12) & 15; if (tag > 0) return tag; }
    return 0;
}

static int route_cmd(Chr *c, Route *r) {   /* devuelve 1 exito, 0 fallo (reintentar) */
    const JV *cmd = jat(r->list, r->idx);
    int code = jint(jget(cmd, "code"), 0);
    const JV *p = jget(cmd, "parameters");
    switch (code) {
        case 0: return -1;
        case 1: return chr_step(c, 2);
        case 2: return chr_step(c, 4);
        case 3: return chr_step(c, 6);
        case 4: return chr_step(c, 8);
        case 5: { bool a = chr_step(c, 4), b = chr_step(c, 2); return a || b; }
        case 6: { bool a = chr_step(c, 6), b = chr_step(c, 2); return a || b; }
        case 7: { bool a = chr_step(c, 4), b = chr_step(c, 8); return a || b; }
        case 8: { bool a = chr_step(c, 6), b = chr_step(c, 8); return a || b; }
        case 9: return chr_step(c, 2 + (rand() % 4) * 2);
        case 10: move_toward(c, W.pl.x, W.pl.y); return 1;
        case 11: move_away(c, W.pl.x, W.pl.y); return 1;
        case 12: return chr_step(c, c->dir);
        case 13: { bool f = c->dirFix; c->dirFix = true; int ok = chr_step(c, rev(c->dir)); c->dirFix = f; return ok; }
        case 14: { c->x += jint(jat(p, 0), 0); c->y += jint(jat(p, 1), 0); return 1; }
        case 15: r->waitCount = jint(jat(p, 0), 0); return 1;
        case 16: if (!c->dirFix) c->dir = 2; return 1;
        case 17: if (!c->dirFix) c->dir = 4; return 1;
        case 18: if (!c->dirFix) c->dir = 6; return 1;
        case 19: if (!c->dirFix) c->dir = 8; return 1;
        case 20: if (!c->dirFix) c->dir = c->dir == 2 ? 4 : c->dir == 4 ? 8 : c->dir == 8 ? 6 : 2; return 1;
        case 21: if (!c->dirFix) c->dir = c->dir == 2 ? 6 : c->dir == 6 ? 8 : c->dir == 8 ? 4 : 2; return 1;
        case 22: if (!c->dirFix) c->dir = rev(c->dir); return 1;
        case 23: case 24: if (!c->dirFix) c->dir = 2 + (rand() % 4) * 2; return 1;
        case 25: if (!c->dirFix) turn_toward(c, W.pl.x, W.pl.y); return 1;
        case 26: if (!c->dirFix) turn_away(c, W.pl.x, W.pl.y); return 1;
        case 27: { int i = jint(jat(p, 0), 0); if (i > 0 && i < MAX_SW) { g_sw[i] = 1; g_refresh = 1; } return 1; }
        case 28: { int i = jint(jat(p, 0), 0); if (i > 0 && i < MAX_SW) { g_sw[i] = 0; g_refresh = 1; } return 1; }
        case 29: c->speed = jint(jat(p, 0), 3); return 1;
        case 30: c->freq = jint(jat(p, 0), 3); return 1;
        case 31: c->walkAnim = true; return 1;
        case 32: c->walkAnim = false; return 1;
        case 33: c->stepAnim = true; return 1;
        case 34: c->stepAnim = false; return 1;
        case 35: c->dirFix = true; return 1;
        case 36: c->dirFix = false; return 1;
        case 37: c->through = true; return 1;
        case 38: c->through = false; return 1;
        case 39: c->transparent = true; return 1;
        case 40: c->transparent = false; return 1;
        case 41: snprintf(c->name, sizeof c->name, "%s", jstr(jat(p, 0), "")); c->index = jint(jat(p, 1), 0); return 1;
        case 42: c->opacity = jint(jat(p, 0), 255); return 1;
        case 44: { const JV *o = jat(p, 0); const char *nm = jstr(jget(o, "name"), ""); if (nm[0]) audio_play(AK_SE, nm, jint(jget(o, "volume"), 90), jint(jget(o, "pitch"), 100), jint(jget(o, "pan"), 0)); return 1; }
        case 45: { SCtx sc = { W.mapId, c->id }; script_exec(jstr(jat(p, 0), ""), &sc); return 1; }
        default: return 1;      /* no soportado: ignorar */
    }
}

static void route_update(Chr *c, Route *r, bool forced) {
    if (!r->list || !r->active) return;
    /* Anti-atasco: una ruta forzada que lleva mucho tiempo activa sin terminar se corta (queda anotado). */
    if (forced && ++r->age > (c->isPlayer ? 1500 : 3600)) {
        logf_("ATASCO: ruta forzada de %s %d cortada tras %d frames (mapa %d, paso %d de %d)", c->isPlayer ? "jugador" : "evento", c->id, r->age, W.mapId, r->idx, jlen(r->list));
        r->active = false; return;
    }
    if (r->waitCount > 0) { r->waitCount--; return; }
    if (chr_moving(c)) return;
    if (r->idx >= jlen(r->list)) { if (r->repeat) r->idx = 0; else { r->active = false; return; } }
    int res = route_cmd(c, r);
    if (res == -1) {        /* fin de la lista */
        if (r->repeat && jlen(r->list) > 1) r->idx = 0; else { r->active = false; if (!forced) r->idx = 0; }
        return;
    }
    if (res || r->skip || ++r->retry > 90) { r->idx++; r->retry = 0; }
}

/* ------------------------------------------------------------ animacion */
static void chr_anim(Chr *c, bool wasMoving) {
    (void)wasMoving;
    float wait = (float)(9 - (c->speed > 8 ? 8 : c->speed)) * 3.0f;
    bool moving = chr_moving(c);
    if (moving && c->walkAnim) c->animCount += 1;
    else if (c->stepAnim || c->pattern != c->origPattern) c->animCount += 1;
    if (c->animCount >= (int)wait) {
        if (!c->stepAnim && c->stopCount > 0) c->pattern = c->origPattern;
        else c->pattern = (c->pattern + 1) % 4;
        c->animCount = 0;
    }
}

static void chr_update_move(Chr *c, bool dash) {
    float dpf = powf(2.0f, (float)(c->speed + (dash ? 1 : 0))) / 256.0f;
    if (c->ry < (float)c->y) c->ry = fminf(c->ry + dpf, (float)c->y); else if (c->ry > (float)c->y) c->ry = fmaxf(c->ry - dpf, (float)c->y);
    if (c->rx < (float)c->x) c->rx = fminf(c->rx + dpf, (float)c->x); else if (c->rx > (float)c->x) c->rx = fmaxf(c->rx - dpf, (float)c->x);
}

/* ------------------------------------------------------------ eventos */
static void event_start(Chr *e) {
    if (!e || !e->list || jlen(e->list) <= 1 || g_main.running) return;
    if (e->trigger >= 0 && e->trigger <= 2) {
        e->locked = true; s_lockev = e->id; s_lockdir = e->dir;
        if (!e->dirFix) turn_toward(e, W.pl.x, W.pl.y);
    }
    interp_setup(&g_main, e->list, W.mapId, e->id, false);
}

static bool start_map_event(int x, int y, int mask, bool normal) {
    if (g_main.running) return false;
    for (int i = 1; i <= W.evMax; i++) {
        Chr *e = &W.ev[i];
        if (!e->active || e->erased || !e->list || jlen(e->list) <= 1 || e->trigger < 0 || e->trigger > 2) continue;   /* como MV: un evento sin comandos no tapa a otro de la misma casilla */
        if (!(mask & (1 << e->trigger))) continue;
        if ((e->prio == 1) != normal || e->x != x || e->y != y) continue;
        event_start(e);
        if (g_main.running) return true;
    }
    return false;
}

/* El ojo de "examinar": el jugador esta parado y de cara a un evento que se activa con A (o encima de uno que esta bajo
   los personajes). Es una suposicion mia sobre como lo hace el juego original. */
bool world_action_hint(void) {
    if (g_main.running || W.tr.pending || W.pl.forced.active || W.pl.locked || W.pl.transparent || chr_moving(&W.pl)) return false;
    int fx = W.pl.x + ddx(W.pl.dir), fy = W.pl.y + ddy(W.pl.dir);
    for (int i = 1; i <= W.evMax; i++) {
        const Chr *e = &W.ev[i];
        if (!e->active || e->erased || !e->list || jlen(e->list) <= 1 || e->trigger != 0) continue;
        if (e->prio == 1 && e->x == fx && e->y == fy) return true;
        if (e->prio != 1 && e->x == W.pl.x && e->y == W.pl.y) return true;
    }
    return false;
}

static void fol_reset(void) {
    for (int i = 0; i < 4; i++) { W.hist[i].x = W.pl.x; W.hist[i].y = W.pl.y; }
    for (int i = 0; i < 3; i++) {
        Chr *f = &W.fol[i];
        f->x = W.pl.x; f->y = W.pl.y; f->rx = (float)f->x; f->ry = (float)f->y; f->dir = W.pl.dir;
    }
    s_lastx = W.pl.x; s_lasty = W.pl.y;
}

/* comando 217 (Reunir seguidores): todos van a la casilla del jugador */
void fol_gather(void) { for (int i = 0; i < 4; i++) { W.hist[i].x = W.pl.x; W.hist[i].y = W.pl.y; } s_lastx = W.pl.x; s_lasty = W.pl.y; }
bool fol_gathered(void) {
    for (int i = 0; i < W.nfol; i++) { const Chr *f = &W.fol[i]; if (f->x != W.pl.x || f->y != W.pl.y || chr_moving(f)) return false; }
    return true;
}

static void fol_update(bool dash) {
    int n = (jbool(jget(DB_SYSTEM, "optFollowers"), true) && !W.folHide) ? g_party_n - 1 : 0;
    if (n > 3) n = 3;
    if (n < 0) n = 0;
    W.nfol = n;
    if (W.pl.x != s_lastx || W.pl.y != s_lasty) {
        int d = abs(W.pl.x - s_lastx) + abs(W.pl.y - s_lasty);
        if (d == 1) { for (int i = 3; i > 0; i--) W.hist[i] = W.hist[i - 1]; W.hist[0].x = s_lastx; W.hist[0].y = s_lasty; }
        else fol_reset();
        s_lastx = W.pl.x; s_lasty = W.pl.y;
    }
    for (int i = 0; i < n; i++) {
        Chr *f = &W.fol[i];
        f->active = true; f->through = true; f->walkAnim = true; f->origPattern = 1; f->opacity = 255; f->prio = 1; f->speed = W.pl.speed;
        f->transparent = W.pl.transparent;
        f->id = 1000 + i;
        snprintf(f->name, sizeof f->name, "%s", actor_char_name(g_party[i + 1]));
        f->index = actor_char_index(g_party[i + 1]);
        int tx = W.hist[i].x, ty = W.hist[i].y;
        if (f->x != tx || f->y != ty) {
            int dx = tx - f->x, dy = ty - f->y;
            f->dir = abs(dx) > abs(dy) ? (dx > 0 ? 6 : 4) : (dy > 0 ? 2 : 8);
            f->x = tx; f->y = ty; f->stopCount = 0;
        }
        bool wasMoving = chr_moving(f);
        chr_update_move(f, dash);
        if (!chr_moving(f)) f->stopCount++;
        chr_anim(f, wasMoving);
    }
}

static void pl_sprite(void) {
    /* Como en RPG Maker: sin nadie en el grupo no hay lider y el jugador NO se dibuja (antes se usaba el actor 1 y en la intro
       del mapa 15 se veia un personaje detras de las imagenes). Cuando entra alguien al grupo (comando 129) aparece solo. */
    int a = g_party_n > 0 ? g_party[0] : 0;
    const char *nm = a > 0 ? actor_char_name(a) : "";
    if (strcmp(nm, W.pl.name) != 0) snprintf(W.pl.name, sizeof W.pl.name, "%s", nm);
    W.pl.index = a > 0 ? actor_char_index(a) : 0;
}

static uint32_t held_dir(void) {
    if (in_held & BTN_DOWN) return 2;
    if (in_held & BTN_LEFT) return 4;
    if (in_held & BTN_RIGHT) return 6;
    if (in_held & BTN_UP) return 8;
    return 0;
}

static void player_update(bool allow) {
    Chr *p = &W.pl;
    bool wasMoving = chr_moving(p);
    bool can = allow && !g_main.running && !p->forced.active && !p->locked && !W.tr.pending;
    bool dash = false;
    if (!wasMoving && can) {
        int d = (int)held_dir();
        if (d) {
            dash = (in_held & BTN_DASH) && !jbool(jget(W.map, "disableDashing"), false);
            if (chr_step(p, d)) g_steps++;
            p->walkAnim = true;
        }
    }
    if (p->forced.active && !wasMoving) route_update(p, &p->forced, true);
    if (wasMoving) dash = (in_held & BTN_DASH) && !jbool(jget(W.map, "disableDashing"), false);
    chr_update_move(p, dash);
    bool moving = chr_moving(p);
    if (!moving) p->stopCount++;
    chr_anim(p, wasMoving);
    fol_update(dash);
    if (wasMoving && !moving && !g_main.running) start_map_event(p->x, p->y, 6, false);
    if (!moving && can && (in_down & BTN_OK) && !g_main.running) {
        if (!start_map_event(p->x, p->y, 1, false))
            start_map_event(p->x + ddx(p->dir), p->y + ddy(p->dir), 7, true);
    }
}

static void event_update(Chr *c) {
    bool wasMoving = chr_moving(c);
    if (!wasMoving) c->stopCount++;
    if (c->forced.active) route_update(c, &c->forced, true);
    else if (!c->locked && !wasMoving && c->list != NULL) {
        if (c->moveType == 3) route_update(c, &c->page, false);
        else if (c->moveType != 0 && c->stopCount > 30 * (5 - c->freq)) {
            if (c->moveType == 1) {
                switch (rand() % 6) { case 0: case 1: chr_step(c, 2 + (rand() % 4) * 2); break; case 2: case 3: case 4: chr_step(c, c->dir); break; default: c->stopCount = 0; }
            } else {
                int sx = abs(c->x - W.pl.x), sy = abs(c->y - W.pl.y);
                if (sx + sy < 20) switch (rand() % 6) { case 0: case 1: case 2: case 3: move_toward(c, W.pl.x, W.pl.y); break; case 4: chr_step(c, 2 + (rand() % 4) * 2); break; default: chr_step(c, c->dir); }
                else chr_step(c, 2 + (rand() % 4) * 2);
            }
        }
    }
    chr_update_move(c, false);
    chr_anim(c, wasMoving);
    if (c->balloon > 0) { c->balloon--; if (c->balloon % 1000 == 0) c->balloon = 0; }
}

/* ------------------------------------------------------------ camara */
void cam_focus(float tx, float ty, int frames) {
    if (frames < 0) { W.camfocus = false; return; }
    W.camfocus = true; W.focx = tx * TILE + TILE / 2; W.focy = ty * TILE + TILE / 2; W.camt = frames > 0 ? frames : 1;
}
static float cam_axis(float t, float scr, float mapPx) {
    if (mapPx <= scr) return -(scr - mapPx) / 2.0f;
    float v = t - scr / 2.0f;
    if (v < 0) v = 0;
    if (v > mapPx - scr) v = mapPx - scr;
    return v;
}
static float cam_clamp(float v, float scr, float mapPx) {
    if (mapPx <= scr) return -(scr - mapPx) / 2.0f;
    if (v < 0) v = 0;
    if (v > mapPx - scr) v = mapPx - scr;
    return v;
}
static void cam_base(float *bx, float *by) {
    float tx = W.camfocus ? W.focx : W.pl.rx * TILE + TILE / 2.0f;
    float ty = W.camfocus ? W.focy : W.pl.ry * TILE + TILE / 2.0f;
    *bx = cam_axis(tx, SCR_W, (float)W.mapW_px); *by = cam_axis(ty, SCR_H, (float)W.mapH_px);
}
/* comando 204 (Desplazar mapa): la vista se mueve 'dist' casillas sin mover al jugador; como en MV, el desplazamiento se
   mantiene despues (la camara sigue al jugador con ese desfase) hasta la siguiente transferencia */
void map_scroll(int dir, int dist, int speed) {
    W.scDir = dir; W.scRest = (float)(dist > 0 ? dist : 0) * TILE;
    W.scSpd = powf(2.0f, (float)(speed > 0 ? speed : 4)) / 256.0f * TILE;
}
bool map_scrolling(void) { return W.scRest > 0.01f; }
void map_set_display(float tx, float ty) {
    float bx, by; cam_base(&bx, &by);
    W.scx = cam_clamp(tx * TILE, SCR_W, (float)W.mapW_px) - bx;
    W.scy = cam_clamp(ty * TILE, SCR_H, (float)W.mapH_px) - by;
    W.scRest = 0; W.camt = 0;
}
static void cam_update(void) {
    float bx, by; cam_base(&bx, &by);
    if (W.scRest > 0) {
        float st = fminf(W.scSpd, W.scRest);
        if (W.scDir == 2) W.scy += st; else if (W.scDir == 8) W.scy -= st; else if (W.scDir == 4) W.scx -= st; else if (W.scDir == 6) W.scx += st;
        W.scRest -= st; if (W.scRest < 0.01f) W.scRest = 0;
    }
    float cx = cam_clamp(bx + W.scx, SCR_W, (float)W.mapW_px), cy = cam_clamp(by + W.scy, SCR_H, (float)W.mapH_px);
    W.scx = cx - bx; W.scy = cy - by;          /* el desfase nunca pasa del borde del mapa */
    if (W.camt > 0) { W.camx += (cx - W.camx) / (float)W.camt; W.camy += (cy - W.camy) / (float)W.camt; W.camt--; }
    else { W.camx = cx; W.camy = cy; }
}

/* ------------------------------------------------------------ transferencia */
void world_set_start(int map, int x, int y, int dir) {
    if (!world_load(map)) return;
    memset(&W.pl, 0, sizeof W.pl);
    W.pl.active = true; W.pl.isPlayer = true; W.pl.speed = 4; W.pl.walkAnim = true; W.pl.origPattern = 1; W.pl.pattern = 1;
    W.pl.opacity = 255; W.pl.prio = 1;
    W.pl.x = x; W.pl.y = y; W.pl.rx = (float)x; W.pl.ry = (float)y; W.pl.dir = dir ? dir : 2;
    pl_sprite();
    fol_reset();
    interp_stop(&g_main);
    memset(&W.tr, 0, sizeof W.tr);
    world_refresh();
    W.camfocus = false; W.camt = 0; cam_update();
}

void world_transfer(int map, int x, int y, int dir, int fade) {
    devlog("TRANSFERENCIA: al mapa %d (%d,%d) dir %d fundido %d; jugador estaba en (%d,%d)", map, x, y, dir, fade, W.pl.x, W.pl.y);
    W.tr.pending = true; W.tr.phase = 0; W.tr.map = map; W.tr.x = x; W.tr.y = y; W.tr.dir = dir; W.tr.fade = fade;
    if (fade != 2) fx_fade(255, 24);
}

static void perform_transfer(void) {
    int d = W.tr.dir ? W.tr.dir : W.pl.dir;
    bool had = W.pl.active;
    bool tr = W.pl.transparent;
    Interp keep = g_main;
    int lk = s_lockev;
    (void)had;
    int fade = W.tr.fade, map = W.tr.map, x = W.tr.x, y = W.tr.y;
    if (!world_load(map)) { W.tr.pending = false; fx_fade(0, 24); logf_("TRANSFER: no se pudo cargar el mapa %d", map); return; }
    W.pl.x = x; W.pl.y = y; W.pl.rx = (float)x; W.pl.ry = (float)y; W.pl.dir = d;
    W.pl.forced.active = false; W.pl.locked = false; W.pl.transparent = tr;
    fol_reset();
    g_main = keep; s_lockev = 0; (void)lk;
    W.tr.pending = false; W.tr.phase = 1;
    world_refresh();
    W.camfocus = false; W.camt = 0; cam_update();
    if (fade != 2) fx_fade(0, 24);
}

/* ------------------------------------------------------------ vigilante anti-atasco */
/* Si el evento principal lleva 20 s esperando algo que no llega (fin de una ruta, una transferencia...) se
   libera y se anota en log.txt con todos los datos, para poder corregir la causa. Tambien destraba al jugador
   si se queda sin control (ruta forzada o bloqueo) sin que haya ningun evento activo. */
static void watchdog(void) {
    static int ev = -1, map = -1, dep = -1, pc = -1, mode = -1, n, idleN, offN;
    if (g_main.running) {
        int d = g_main.depth > 0 ? g_main.depth : 1;
        int cpc = g_main.fr[d - 1].pc;
        bool legit = g_main.mode == WM_FRAMES || g_main.mode == WM_MSG || g_main.mode == WM_CHOICE || msg_busy() || choice_busy();
        if (legit || g_main.evId != ev || g_main.mapId != map || d != dep || cpc != pc || g_main.mode != mode) {
            n = 0; ev = g_main.evId; map = g_main.mapId; dep = d; pc = cpc; mode = g_main.mode;
        } else if (++n >= 1200) {
            const JV *cmd = jat(g_main.fr[d - 1].list, cpc);
            logf_("ATASCO: evento %d (mapa %d) esperando hace %d frames: modo %d, comando %d, arg %d, transfer pendiente %d",
                  g_main.evId, W.mapId, n, g_main.mode, jint(jget(cmd, "code"), 0), g_main.arg, W.tr.pending);
            if (g_main.mode == WM_ROUTE) { Chr *c = chr_get(g_main.arg, &g_main); if (c) { logf_("ATASCO: personaje %d en (%d,%d) ruta paso %d/%d", g_main.arg, c->x, c->y, c->forced.idx, jlen(c->forced.list)); c->forced.active = false; } }
            if (g_main.mode == WM_TRANSFER) { W.tr.pending = false; fx_fade(0, 24); }
            g_main.mode = WM_NONE; n = 0;
        }
    } else n = 0;
    if (!g_main.running && !msg_busy() && !choice_busy() && !W.tr.pending && (W.pl.forced.active || W.pl.locked)) {
        if (++idleN >= 600) { logf_("ATASCO: jugador sin control sin evento (mapa %d, ruta %d, bloqueado %d): liberado", W.mapId, W.pl.forced.active, W.pl.locked); W.pl.forced.active = false; W.pl.locked = false; idleN = 0; }
    } else idleN = 0;
    /* camara fija (FocusCamera) con el jugador fuera de la vista y sin evento: se devuelve al jugador */
    if (W.camfocus && !g_main.running && !W.tr.pending) {
        float px = W.pl.rx * TILE + TILE / 2.0f - W.camx, py = W.pl.ry * TILE + TILE / 2.0f - W.camy;
        if (px < -4 || px > SCR_W + 4 || py < -4 || py > SCR_H + 4) {
            if (++offN >= 120) { logf_("CAMARA: jugador fuera de vista con la camara fija (mapa %d): se libera", W.mapId); W.camfocus = false; W.camt = 20; offN = 0; }
        } else offN = 0;
    } else offN = 0;
}

/* ------------------------------------------------------------ actualizacion */
static uint32_t s_chg;   /* cuenta los cambios de interruptores / variables / interruptores propios */
static uint32_t state_sig(void) {
    uint32_t h = s_chg * 2654435761u;
    for (int i = 0; i < MAX_VAR; i++) h = (h ^ (uint32_t)g_var[i]) * 16777619u;
    return h;
}
/* Un evento automatico (autorun) que se repite sin cambiar NINGUN interruptor ni variable no termina nunca en
   el original (cambiaria algo): es un bucle. Despues de 90 repeticiones seguidas se desactiva en este mapa. */
static bool autorun_loop(int ev) {
    static int lastEv = -1, lastMap = -1, rep; static uint32_t lastSig;
    uint32_t sg = state_sig();
    if (ev == lastEv && W.mapId == lastMap && sg == lastSig) rep++;
    else { lastEv = ev; lastMap = W.mapId; lastSig = sg; rep = 0; }
    if (rep >= 90) {
        logf_("ATASCO: evento automatico %d (mapa %d) se repite sin cambiar nada: desactivado", ev, W.mapId);
        rep = 0; lastEv = -1;
        return true;
    }
    return false;
}

void world_update(bool allow) {
    if (!W.loaded) return;
    if (g_refresh) { world_refresh(); s_chg++; }
    if (W.tr.pending) {
        if (W.tr.fade == 2 || !fx_busy()) {
            if (W.tr.phase == 0) W.tr.phase = 2;        /* un frame mostrando LOADING */
            else perform_transfer();
        }
        return;
    }
    /* eventos automaticos */
    if (!g_main.running && !msg_busy()) {
        if (g_start_req > 0 && g_start_req < MAX_EV) { Chr *e = &W.ev[g_start_req]; g_start_req = 0; if (e->active) event_start(e); }
        if (!g_main.running && g_ce_req > 0) { const JV *ce = jat(DB_COMMON, g_ce_req); g_ce_req = 0; if (ce && jlen(jget(ce, "list")) > 1) interp_setup(&g_main, jget(ce, "list"), W.mapId, 0, false); }
        for (int i = 1; i <= W.evMax && !g_main.running; i++) {
            Chr *e = &W.ev[i];
            if (e->active && !e->erased && e->trigger == 3 && e->list && jlen(e->list) > 1) {
                if (autorun_loop(i)) { e->erased = true; W.camfocus = false; W.camt = 20; g_refresh = 1; continue; }
                interp_setup(&g_main, e->list, W.mapId, i, false);
            }
        }
        int nc = jlen(DB_COMMON);
        for (int i = 1; i < nc && !g_main.running; i++) {
            const JV *ce = jat(DB_COMMON, i);
            if (jint(jget(ce, "trigger"), 0) == 1) {
                int sw = jint(jget(ce, "switchId"), 0);
                if (sw > 0 && sw < MAX_SW && g_sw[sw] && jlen(jget(ce, "list")) > 1) interp_setup(&g_main, jget(ce, "list"), W.mapId, 0, false);
            }
        }
    }
    /* paralelos de mapa */
    for (int i = 1; i <= W.evMax; i++) {
        Chr *e = &W.ev[i];
        if (!e->active || e->erased || e->trigger != 4 || !e->list || jlen(e->list) <= 1) continue;
        Interp *pi_ = &W.par_i[i];
        if (!pi_->running) interp_setup(pi_, e->list, W.mapId, i, true);
        interp_update(pi_);
    }
    /* paralelos comunes */
    {
        int nc = jlen(DB_COMMON);
        if (nc > s_nce) { s_ce = (Interp *)realloc(s_ce, (size_t)nc * sizeof(Interp)); memset(s_ce + s_nce, 0, (size_t)(nc - s_nce) * sizeof(Interp)); s_nce = nc; }
        for (int i = 1; i < nc; i++) {
            const JV *ce = jat(DB_COMMON, i);
            if (jint(jget(ce, "trigger"), 0) != 2) continue;
            int sw = jint(jget(ce, "switchId"), 0);
            if (!(sw > 0 && sw < MAX_SW && g_sw[sw])) { s_ce[i].running = false; continue; }
            if (!s_ce[i].running) interp_setup(&s_ce[i], jget(ce, "list"), W.mapId, 0, true);
            interp_update(&s_ce[i]);
        }
    }
    bool was = g_main.running;
    interp_update(&g_main);
    if (was && !g_main.running && s_lockev > 0) {
        Chr *e = &W.ev[s_lockev];
        if (e->active && e->locked) { e->locked = false; if (!e->dirFix) e->dir = s_lockdir; }
        s_lockev = 0;
    }
    watchdog();
    pl_sprite();
    player_update(allow);
    if (W.pl.balloon > 0) { W.pl.balloon--; if (W.pl.balloon % 1000 == 0) W.pl.balloon = 0; }
    for (int i = 1; i <= W.evMax; i++) if (W.ev[i].active) event_update(&W.ev[i]);
    cam_update();
}
