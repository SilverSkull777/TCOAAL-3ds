// Evaluador de expresiones/scripts de MV (subconjunto) para el port
#include "tc.h"
#include <ctype.h>

int g_start_req = 0;

typedef struct { double n; const char *s; } Val;
typedef struct { const char *p; const SCtx *c; } S;
static double expr(S *s, const char **str);

static void ws(S *s) { while (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r') s->p++; }

static void log_once(const char *key) {
    static char seen[48][48]; static int n;
    for (int i = 0; i < n; i++) if (!strcmp(seen[i], key)) return;
    if (n < 48) { snprintf(seen[n], 48, "%s", key); n++; }
    logf_("SCRIPT desconocido: %s", key);
}

static int tile_dir(int d) { return d; }

static double do_call(const char *k, double *a, const char **as, int n, const SCtx *c) {
    (void)as; (void)tile_dir;
    #define IS(x) (!strcmp(k, x))
    if (IS("$gameVariables.value")) return (n > 0 && a[0] >= 0 && a[0] < MAX_VAR) ? g_var[(int)a[0]] : 0;
    if (IS("$gameVariables.setValue")) { if (n > 1 && a[0] >= 0 && a[0] < MAX_VAR) { if (g_var[(int)a[0]] != (int)a[1]) g_refresh = 1; g_var[(int)a[0]] = (int)a[1]; } return 0; }
    if (IS("$gameSwitches.value")) return (n > 0 && a[0] >= 0 && a[0] < MAX_SW) ? g_sw[(int)a[0]] : 0;
    if (IS("$gameSwitches.setValue")) { if (n > 1 && a[0] >= 0 && a[0] < MAX_SW) { if (g_sw[(int)a[0]] != (a[1] != 0)) { g_sw[(int)a[0]] = a[1] != 0; g_refresh = 1; } } return 0; }
    if (IS("$gameSelfSwitches.setValue") || IS("$gameSelfSwitches.value")) {
        if (n < 3) return 0;
        int ch = (as[2] && as[2][0]) ? as[2][0] - 'A' + 1 : 1;
        if (IS("$gameSelfSwitches.value")) return ss_get((int)a[0], (int)a[1], ch);
        if (n > 3) ss_set((int)a[0], (int)a[1], ch, a[3] != 0);
        return 0;
    }
    if (IS("$gameMap.event.start")) { if (n > 0) g_start_req = (int)a[0]; return 0; }
    if (IS("$gameMap.event.x")) { Chr *e = (n > 0 && a[0] > 0 && a[0] < MAX_EV) ? &W.ev[(int)a[0]] : NULL; return e && e->active ? e->x : 0; }
    if (IS("$gameMap.event.y")) { Chr *e = (n > 0 && a[0] > 0 && a[0] < MAX_EV) ? &W.ev[(int)a[0]] : NULL; return e && e->active ? e->y : 0; }
    if (IS("$gamePlayer.setTransparent")) { W.pl.transparent = n > 0 && a[0] != 0; return 0; }
    if (IS("$gamePlayer.setDirection")) { if (n > 0) W.pl.dir = (int)a[0]; return 0; }
    if (IS("$gamePlayer.locate")) { if (n > 1) { W.pl.x = (int)a[0]; W.pl.y = (int)a[1]; W.pl.rx = (float)W.pl.x; W.pl.ry = (float)W.pl.y; } return 0; }
    if (IS("$gamePlayer.followers.hide")) { W.folHide = true; return 0; }
    if (IS("$gamePlayer.followers.show")) { W.folHide = false; return 0; }
    if (IS("$gamePlayer.followers.setVisible")) { W.folHide = !(n > 0 && a[0] != 0); return 0; }
    if (!strncmp(k, "$gameMap.event.", 15) && n > 0 && a[0] > 0 && a[0] < MAX_EV && W.ev[(int)a[0]].active) {
        Chr *e = &W.ev[(int)a[0]]; const char *m = k + 15;
        if (!strcmp(m, "setTransparent")) { e->transparent = n > 1 && a[1] != 0; return 0; }
        if (!strcmp(m, "setOpacity")) { e->opacity = n > 1 ? (int)a[1] : 255; return 0; }
        if (!strcmp(m, "setDirection")) { if (n > 1) e->dir = (int)a[1]; return 0; }
        if (!strcmp(m, "locate")) { if (n > 2) { e->x = (int)a[1]; e->y = (int)a[2]; e->rx = (float)e->x; e->ry = (float)e->y; } return 0; }
        if (!strcmp(m, "erase")) { e->erased = true; g_refresh = 1; return 0; }
    }
    if (IS("$gamePlayer.isMoving")) return chr_moving(&W.pl);
    if (IS("$gamePlayer.isDashing")) return chr_moving(&W.pl) && (in_held & BTN_DASH) != 0;
    if (IS("$gamePlayer.canMove")) return !g_main.running && !msg_busy() && !choice_busy();
    if (IS("$gamePlayer.isNormal")) return 1;
    if (IS("$gamePlayer.isInVehicle") || IS("$gamePlayer.isDebugThrough") || IS("$gamePlayer.isJumping")) return 0;
    if (IS("$gamePlayer.xWithDirection")) return n > 0 ? W.pl.x + (a[0] == 4 ? -1 : a[0] == 6 ? 1 : 0) : W.pl.x;
    if (IS("$gamePlayer.yWithDirection")) return n > 0 ? W.pl.y + (a[0] == 8 ? -1 : a[0] == 2 ? 1 : 0) : W.pl.y;
    if (IS("$gamePlayer.regionId")) return (W.region && W.pl.x >= 0 && W.pl.y >= 0 && W.pl.x < W.w && W.pl.y < W.h) ? W.region[W.pl.y * W.w + W.pl.x] : 0;
    if (IS("$gameMap.regionId")) return (n > 1 && W.region && a[0] >= 0 && a[1] >= 0 && a[0] < W.w && a[1] < W.h) ? W.region[(int)a[1] * W.w + (int)a[0]] : 0;
    if (IS("$gameMap.eventIdXy")) {
        if (n > 1) for (int i = 1; i <= W.evMax; i++) { const Chr *e = &W.ev[i]; if (e->active && !e->erased && e->x == (int)a[0] && e->y == (int)a[1]) return i; }
        return 0;
    }
    if (IS("$gameMap.isEventRunning")) return g_main.running;
    if (IS("$gameMessage.isBusy")) return msg_busy() || choice_busy();
    if (IS("$gameMap.mapId")) return W.mapId;
    if (IS("$gamePlayer.x")) return W.pl.x;
    if (IS("$gamePlayer.y")) return W.pl.y;
    if (IS("$gamePlayer.direction")) return W.pl.dir;
    if (IS("$gamePlayer.reserveTransfer")) { if (n >= 3) world_transfer((int)a[0], (int)a[1], (int)a[2], n > 3 ? (int)a[3] : 0, n > 4 ? (int)a[4] : 0); return 0; }
    if (IS("$gameParty.hasItem")) return (n > 0 && a[0] >= 0 && a[0] < MAX_ITEMS) ? g_items[(int)a[0]] > 0 : 0;
    if (IS("$gameParty.numItems")) return (n > 0 && a[0] >= 0 && a[0] < MAX_ITEMS) ? g_items[(int)a[0]] : 0;
    if (IS("$gameParty.gainItem")) { if (n > 1 && a[0] >= 0 && a[0] < MAX_ITEMS) { g_items[(int)a[0]] += (int)a[1]; if (g_items[(int)a[0]] < 0) g_items[(int)a[0]] = 0; g_refresh = 1; } return 0; }
    if (IS("$gameParty.size") || IS("$gameParty.members.length")) return g_party_n;
    if (IS("$gameSystem.disableSave")) { g_save_disabled = true; return 0; }
    if (IS("$gameSystem.enableSave")) { g_save_disabled = false; return 0; }
    if (IS("$gameSystem.disableMenu")) { g_menu_disabled = true; return 0; }
    if (IS("$gameSystem.enableMenu")) { g_menu_disabled = false; return 0; }
    if (IS("$gameSystem.isSaveEnabled")) return !g_save_disabled;
    if (IS("$gameSystem.isMenuEnabled")) return !g_menu_disabled;
    if (IS("this.eventId") || IS("this._eventId")) return c ? c->evId : 0;
    if (IS("$gameTemp.isPlaytest")) return 0;
    if (IS("Math.random")) return rand() / (RAND_MAX + 1.0);
    if (IS("Math.randomInt")) return n > 0 && a[0] >= 1 ? rand() % (int)a[0] : 0;
    if (IS("Math.floor")) return n ? floor(a[0]) : 0;
    if (IS("Math.ceil")) return n ? ceil(a[0]) : 0;
    if (IS("Math.round")) return n ? floor(a[0] + 0.5) : 0;
    if (IS("Math.abs")) return n ? fabs(a[0]) : 0;
    if (IS("Math.max")) { double m = n ? a[0] : 0; for (int i = 1; i < n; i++) if (a[i] > m) m = a[i]; return m; }
    if (IS("Math.min")) { double m = n ? a[0] : 0; for (int i = 1; i < n; i++) if (a[i] < m) m = a[i]; return m; }
    if (IS("Math.randomInt")) return 0;
    if (IS("DataManager.autoSave")) { if (!g_save_disabled) save_game(0); return 0; }
    if (!strncmp(k, "$bust.", 6)) {
        int b = n > 0 ? (int)a[0] : 0;
        if (IS("$bust.clear")) bust_clear(b, n > 1 ? (int)a[1] : 30);
        else if (IS("$bust.loadBitmap")) { if (n > 2) bust_load(b, as[2]); }
        else if (IS("$bust.mirror")) bust_mirror(b);
        else log_once(k);
        return 0;
    }
    /* funciones propias del juego, sin definir: se ignoran (ver log) */
    log_once(k);
    return 0;
    #undef IS
}

/* ---- parser ------------------------------------------------------ */
static bool idchar(char ch) { return isalnum((unsigned char)ch) || ch == '_' || ch == '$'; }

static const char *parse_strlit(S *s, char *buf, int cap) {
    char q = *s->p++;
    int n = 0;
    while (*s->p && *s->p != q) { if (*s->p == '\\' && s->p[1]) s->p++; if (n < cap - 1) buf[n++] = *s->p; s->p++; }
    if (*s->p) s->p++;
    buf[n] = 0;
    return buf;
}

/* argumentos: dentro de ( ) o [ ]; los arrays literales se aplanan */
static void args(S *s, char close, double *a, const char **as, char (*sb)[48], int *n) {
    ws(s);
    while (*s->p && *s->p != close) {
        if (*n >= 8) { /* demasiados */ int d = 0; while (*s->p && !(d == 0 && *s->p == close)) { if (*s->p == '(' || *s->p == '[') d++; if (*s->p == ')' || *s->p == ']') d--; s->p++; } break; }
        if (*s->p == '[') { s->p++; args(s, ']', a, as, sb, n); if (*s->p == ']') s->p++; }
        else if (*s->p == '\'' || *s->p == '"') { parse_strlit(s, sb[*n], 48); as[*n] = sb[*n]; a[*n] = 0; (*n)++; }
        else if (*s->p == '{') { int d = 0; do { if (*s->p == '{') d++; if (*s->p == '}') d--; s->p++; } while (*s->p && d > 0); a[*n] = 0; as[*n] = ""; (*n)++; }
        else { a[*n] = expr(s, NULL); as[*n] = NULL; (*n)++; }
        ws(s);
        if (*s->p == ',') { s->p++; ws(s); }
    }
}

static double primary(S *s) {
    ws(s);
    char ch = *s->p;
    if (ch == '(') { s->p++; double v = expr(s, NULL); ws(s); if (*s->p == ')') s->p++; return v; }
    if (ch == '!') { s->p++; return primary(s) == 0; }
    if (ch == '-') { s->p++; return -primary(s); }
    if (ch == '+') { s->p++; return primary(s); }
    if (isdigit((unsigned char)ch) || ch == '.') { char *e; double v = strtod(s->p, &e); s->p = e; return v; }
    if (ch == '\'' || ch == '"') { char b[48]; parse_strlit(s, b, 48); return 0; }
    if (idchar(ch)) {
        char key[96]; int kl = 0;
        double a[8]; const char *as[8]; char sb[8][48]; int n = 0;
        for (;;) {
            while (idchar(*s->p) && kl < 90) key[kl++] = *s->p++;
            if (*s->p == '(') { s->p++; args(s, ')', a, as, sb, &n); if (*s->p == ')') s->p++; }
            else if (*s->p == '[') { s->p++; args(s, ']', a, as, sb, &n); if (*s->p == ']') s->p++; }
            if (*s->p == '.' && idchar(s->p[1])) { key[kl++] = '.'; s->p++; continue; }
            break;
        }
        key[kl] = 0;
        if (!strcmp(key, "true")) return 1;
        if (!strcmp(key, "false") || !strcmp(key, "null") || !strcmp(key, "undefined")) return 0;
        return do_call(key, a, as, n, s->c);
    }
    s->p++;     /* caracter inesperado */
    return 0;
}

static double mul(S *s) {
    double v = primary(s);
    for (;;) {
        ws(s);
        char o = *s->p;
        if (o == '*') { s->p++; v *= primary(s); }
        else if (o == '/') { s->p++; double d = primary(s); v = d != 0 ? v / d : 0; }
        else if (o == '%') { s->p++; double d = primary(s); v = d != 0 ? fmod(v, d) : 0; }
        else return v;
    }
}
static double add(S *s) {
    double v = mul(s);
    for (;;) {
        ws(s);
        if (*s->p == '+') { s->p++; v += mul(s); }
        else if (*s->p == '-') { s->p++; v -= mul(s); }
        else return v;
    }
}
static double rel(S *s) {
    double v = add(s);
    for (;;) {
        ws(s);
        if (s->p[0] == '<' && s->p[1] == '=') { s->p += 2; v = v <= add(s); }
        else if (s->p[0] == '>' && s->p[1] == '=') { s->p += 2; v = v >= add(s); }
        else if (s->p[0] == '<' && s->p[1] != '<') { s->p++; v = v < add(s); }
        else if (s->p[0] == '>' && s->p[1] != '>') { s->p++; v = v > add(s); }
        else return v;
    }
}
static double eq(S *s) {
    double v = rel(s);
    for (;;) {
        ws(s);
        if (s->p[0] == '=' && s->p[1] == '=') { s->p += 2; if (*s->p == '=') s->p++; v = v == rel(s); }
        else if (s->p[0] == '!' && s->p[1] == '=') { s->p += 2; if (*s->p == '=') s->p++; v = v != rel(s); }
        else return v;
    }
}
static double land(S *s) {
    double v = eq(s);
    for (;;) { ws(s); if (s->p[0] == '&' && s->p[1] == '&') { s->p += 2; double r = eq(s); v = (v != 0 && r != 0); } else return v; }
}
static double lor(S *s) {
    double v = land(s);
    for (;;) { ws(s); if (s->p[0] == '|' && s->p[1] == '|') { s->p += 2; double r = land(s); v = (v != 0 || r != 0); } else return v; }
}
static double expr(S *s, const char **str) {
    (void)str;
    double v = lor(s);
    ws(s);
    if (*s->p == '?') {      /* ternario */
        s->p++; double a = expr(s, NULL); ws(s);
        if (*s->p == ':') s->p++;
        double b = expr(s, NULL);
        return v != 0 ? a : b;
    }
    return v;
}

double script_eval(const char *e, const SCtx *c) {
    S s = { e, c };
    return expr(&s, NULL);
}

/* sentencias separadas por ';' o saltos de linea */
void script_exec(const char *code, const SCtx *c) {
    S s = { code, c };
    for (;;) {
        ws(&s);
        while (*s.p == ';') { s.p++; ws(&s); }
        if (!*s.p) break;
        const char *before = s.p;
        /* asignacion simple "$gameVariables... = x" no usada; ejecutar expresion */
        expr(&s, NULL);
        ws(&s);
        if (s.p == before) s.p++;       /* evita bucles */
        else if (*s.p && *s.p != ';' && *s.p != '\n') {
            /* resto no entendido: saltar hasta ';' */
            while (*s.p && *s.p != ';') s.p++;
        }
    }
}
