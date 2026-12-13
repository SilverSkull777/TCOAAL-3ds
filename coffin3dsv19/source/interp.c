// Interprete de eventos estilo RPG Maker MV
#include "tc.h"

/* Diagnostico de intros y escenas con imagenes: anota (como maximo 400 lineas por sesion) mostrar/mover/borrar imagen, fundidos y tintes */
#define EVLOG(...) do { } while (0)

Interp g_main;
int g_unknown_cmds[512];

/* ---------------------------------------------------------- textos */
void resolve_text(const char *in, char *out, int cap) {
    int n = 0;
    while (*in && n < cap - 1) {
        int kind = 0;
        if (!strncmp(in, "(lines)[", 8)) kind = 1;
        else if (!strncmp(in, "(label)[", 8)) kind = 2;
        else if (!strncmp(in, "(menu)[", 7)) kind = 3;
        if (kind) {
            const char *q = in + (kind == 3 ? 7 : 8);
            const char *e = strchr(q, ']');
            if (e && e - q < 60) {
                char id[64]; memcpy(id, q, (size_t)(e - q)); id[e - q] = 0;
                char buf[2048]; const char *r = NULL;
                if (kind == 1) { if (text_lines(id, buf, sizeof buf)) r = buf; }
                else if (kind == 2) r = text_label(id);
                else r = text_menu(id);
                if (r) { int l = (int)strlen(r); if (n + l >= cap) l = cap - 1 - n; memcpy(out + n, r, (size_t)l); n += l; }
                in = e + 1;
                continue;
            }
        }
        out[n++] = *in++;
    }
    out[n] = 0;
}

/* ---------------------------------------------------------- utilidades */
static const JV *cmd_at(const Frame *f, int i) { return jat(f->list, i); }
static int ccode(const JV *c) { return jint(jget(c, "code"), 0); }
static int cindent(const JV *c) { return jint(jget(c, "indent"), 0); }
static const JV *cpar(const JV *c) { return jget(c, "parameters"); }
static int pi(const JV *c, int i) { return jint(jat(cpar(c), i), 0); }
static const char *ps(const JV *c, int i) { return jstr(jat(cpar(c), i), ""); }

void interp_setup(Interp *in, const JV *list, int mapId, int evId, bool parallel) {
    if (g_devlog) devlog("EVENTO %d: empieza (%s, %d comandos, mapa %d)", evId, parallel ? "paralelo" : "principal", jlen(list), mapId);
    memset(in, 0, sizeof *in);
    in->running = list != NULL && jlen(list) > 0;
    in->parallel = parallel; in->evId = evId; in->mapId = mapId;
    in->depth = 1; in->fr[0].list = list; in->fr[0].pc = -1;
    memset(in->fr[0].br, 0, sizeof in->fr[0].br);
}
void interp_stop(Interp *in) { in->running = false; in->depth = 0; in->mode = WM_NONE; }

static void skip_branch(Frame *f, int indent) {
    for (;;) {
        const JV *n = cmd_at(f, f->pc + 1);
        if (!n || cindent(n) <= indent) break;
        f->pc++;
    }
}

static int cmp_op(int a, int b, int op) {
    switch (op) { case 0: return a == b; case 1: return a >= b; case 2: return a <= b; case 3: return a > b; case 4: return a < b; default: return a != b; }
}

static bool eval_cond(Interp *in, const JV *c) {
    const JV *p = cpar(c);
    int t = jint(jat(p, 0), 0);
    switch (t) {
        case 0: { int id = jint(jat(p, 1), 0); bool v = id > 0 && id < MAX_SW && g_sw[id]; return jint(jat(p, 2), 0) == 0 ? v : !v; }
        case 1: { int a = g_var[jint(jat(p, 1), 0) & 2047]; int b = jint(jat(p, 2), 0) == 0 ? jint(jat(p, 3), 0) : g_var[jint(jat(p, 3), 0) & 2047]; return cmp_op(a, b, jint(jat(p, 4), 0)); }
        case 2: { int ch = jstr(jat(p, 1), "A")[0] - 'A' + 1; bool v = ss_get(in->mapId, in->evId, ch); return jint(jat(p, 2), 0) == 0 ? v : !v; }
        case 3: { if (!timer_on()) return false; int sec = timer_seconds(), v = jint(jat(p, 1), 0);       /* temporizador */
                  return jint(jat(p, 2), 0) == 0 ? sec >= v : sec <= v; }
        case 4: {      /* personaje: 0 en el grupo, 1 nombre; lo demas (clase, habilidad, equipo, estado) no existe en este juego */
            int a = jint(jat(p, 1), 0), k = jint(jat(p, 2), 0);
            if (k == 0) return party_has(a);
            if (k == 1) return !strcmp(actor_name(a), jstr(jat(p, 3), ""));
            return false;
        }
        case 6: { Chr *ch = chr_get(jint(jat(p, 1), 0), in); return ch && ch->dir == jint(jat(p, 2), 0); }
        case 7: { int v = jint(jat(p, 1), 0), op = jint(jat(p, 2), 0); return op == 0 ? g_gold >= v : op == 1 ? g_gold <= v : g_gold < v; }   /* oro */
        case 8: { int id = jint(jat(p, 1), 0); return id >= 0 && id < MAX_ITEMS && g_items[id] > 0; }
        case 9: { int id = jint(jat(p, 1), 0); return id > 0 && id < MAX_ITEMS && g_weapons[id] > 0; }      /* arma */
        case 10: { int id = jint(jat(p, 1), 0); return id > 0 && id < MAX_ITEMS && g_armors[id] > 0; }     /* armadura */
        case 13: return false;                                                                             /* vehiculo */
        case 11: { const char *b = jstr(jat(p, 1), ""); uint32_t m = !strcmp(b, "ok") ? BTN_OK : !strcmp(b, "cancel") || !strcmp(b, "escape") ? BTN_CANCEL :
                       !strcmp(b, "shift") ? BTN_DASH : !strcmp(b, "up") ? BTN_UP : !strcmp(b, "down") ? BTN_DOWN : !strcmp(b, "left") ? BTN_LEFT :
                       !strcmp(b, "right") ? BTN_RIGHT : !strcmp(b, "control") ? BTN_FAST : 0; return (in_held & m) != 0; }
        case 12: { SCtx sc = { in->mapId, in->evId }; return script_eval(jstr(jat(p, 1), "0"), &sc) != 0; }
        default: return false;
    }
}

static void do_var(Interp *in, const JV *c) {
    const JV *p = cpar(c);
    int a = jint(jat(p, 0), 0), b = jint(jat(p, 1), 0), op = jint(jat(p, 2), 0), type = jint(jat(p, 3), 0);
    int v1 = jint(jat(p, 4), 0), v2 = jint(jat(p, 5), 0), val = 0;
    switch (type) {
        case 0: val = v1; break;
        case 1: val = g_var[v1 & 2047]; break;
        case 2: val = v1 + (v2 >= v1 ? rand() % (v2 - v1 + 1) : 0); break;
        case 3: {      /* datos del juego (numeracion de MV: 0 objeto, 5 personaje, 6 grupo, 7 otros) */
            if (v1 == 0) val = (v2 >= 0 && v2 < MAX_ITEMS) ? g_items[v2] : 0;
            else if (v1 == 1) val = (v2 >= 0 && v2 < MAX_ITEMS) ? g_weapons[v2] : 0;
            else if (v1 == 2) val = (v2 >= 0 && v2 < MAX_ITEMS) ? g_armors[v2] : 0;
            else if (v1 == 3) { int what = jint(jat(p, 6), 0); val = what == 0 ? 1 : 0; }   /* personaje: nivel 1, sin estadisticas de combate */
            else if (v1 == 5) {    /* personaje: v2 = id, p[6] = dato */
                int what = jint(jat(p, 6), 0);
                Chr *ch = chr_get(v2, in);
                if (ch) switch (what) {
                    case 0: val = ch->x; break;
                    case 1: val = ch->y; break;
                    case 2: val = ch->dir; break;
                    /* posicion en pantalla EN PIXELES DEL JUEGO ORIGINAL (1280x720), que es lo que usan las imagenes.
                       Antes se devolvia la posicion del mapa en pixeles de 3DS, asi que los efectos pegados al
                       personaje (luces, brillos, simbolos) salian fuera de sitio. */
                    case 3: val = (int)floorf(((ch->rx * TILE + TILE / 2.0f) - W.camx) / 0.3125f + 0.5f); break;
                    case 4: val = (int)floorf(((ch->ry * TILE + TILE - 2.0f) - W.camy - VY) / 0.3125f + 0.5f); break;
                }
            } else if (v1 == 6) val = (v2 >= 0 && v2 < g_party_n) ? g_party[v2] : 0;
            else if (v1 == 7) {   /* otros: 0 mapa, 1 grupo, 2 oro, 3 pasos, 4 tiempo de juego, 5 temporizador, 6 guardados */
                switch (v2) { case 0: val = W.mapId; break; case 1: val = g_party_n; break; case 2: val = g_gold; break; case 3: val = g_steps; break;
                              case 4: val = (int)(g_playframes / 60); break; case 5: val = timer_on() ? timer_seconds() : 0; break; case 6: val = g_savecount; break; default: val = 0; }
            }
            break;
        }
        case 4: { SCtx sc = { in->mapId, in->evId }; val = (int)script_eval(jstr(jat(p, 4), "0"), &sc); break; }
    }
    for (int i = a; i <= b && i < MAX_VAR; i++) {
        if (i < 1) continue;
        int *d = &g_var[i]; int old = *d;
        switch (op) {
            case 0: *d = val; break; case 1: *d += val; break; case 2: *d -= val; break; case 3: *d *= val; break;
            case 4: if (val) *d /= val; break; case 5: if (val) *d %= val; break;
        }
        if (*d != old) g_refresh = 1;
    }
}

/* texto: reune 401 consecutivos */
static void do_message(Interp *in, Frame *f, const JV *c) {
    char raw[4096]; raw[0] = 0;
    int len = 0;
    for (;;) {
        const JV *n = cmd_at(f, f->pc + 1);
        if (!n || ccode(n) != 401) break;
        f->pc++;
        char tmp[3072];
        resolve_text(ps(n, 0), tmp, sizeof tmp);
        int l = (int)strlen(tmp);
        if (len > 0 && len + 1 < (int)sizeof raw) raw[len++] = '\n';
        if (len + l >= (int)sizeof raw) l = (int)sizeof raw - 1 - len;
        memcpy(raw + len, tmp, (size_t)l); len += l; raw[len] = 0;
    }
    msg_show(ps(c, 0), pi(c, 1), pi(c, 2), pi(c, 3), raw);
    const JV *n = cmd_at(f, f->pc + 1);
    if (n && ccode(n) == 102) return;     /* la eleccion convive con el mensaje */
    in->mode = WM_MSG;
}

static void do_choices(Interp *in, Frame *f, const JV *c) {
    const JV *items = jat(cpar(c), 0);
    static char buf[8][256];
    const char *ptr[8]; int n = 0;
    for (int i = 0; i < jlen(items) && i < 8; i++) { resolve_text(jstr(jat(items, i), ""), buf[i], 256); ptr[n++] = buf[i]; }
    int cancel = jint(jat(cpar(c), 1), -2), def = jint(jat(cpar(c), 2), 0);
    choice_show(ptr, n, cancel, def);
    in->mode = WM_CHOICE; in->arg = cindent(c);
    (void)f;
}

static void do_plugin(const char *s) {
    devlog("PLUGIN: \"%s\"", s);
    char name[64]; int a[4] = { 0, 0, 0, 0 }; int n = 0;
    const char *sp = strchr(s, ' ');
    size_t l = sp ? (size_t)(sp - s) : strlen(s);
    if (l >= sizeof name) l = sizeof name - 1;
    memcpy(name, s, l); name[l] = 0;
    while (sp && n < 4) { sp++; a[n++] = atoi(sp); sp = strchr(sp, ' '); }
    if (!strcmp(name, "FocusCamera")) {
        const char *r = sp ? strchr(s, ' ') : NULL;
        while (r && *r == ' ') r++;
        if (r && ((*r >= 'a' && *r <= 'z') || (*r >= 'A' && *r <= 'Z'))) {      /* formas con palabra: player / reset / event N */
            if (!strncmp(r, "event", 5)) { int id = atoi(r + 5); const char *q = strchr(r + 5, ' '); int fr = 0; while (q && *q == ' ') q++; if (q) { const char *q2 = strchr(q, ' '); fr = atoi(q2 ? q2 + 1 : "0"); (void)fr; }
                if (id > 0 && id < MAX_EV && W.ev[id].active) { cam_focus((float)W.ev[id].x, (float)W.ev[id].y, 30); return; } }
            cam_focus(0, 0, -1); return;       /* player, reset, off... */
        }
        if (a[0] < 0 || a[1] < 0) { cam_focus(0, 0, -1); return; }
        cam_focus((float)a[0], (float)a[1], a[2]); return;
    }
    if (!strcmp(name, "WaitForCamera") || !strcmp(name, "achv")) return;
    /* inv_leyley / inv_ashley: ningun plugin del juego los reconoce (revisados los 19 de www/js/plugins), asi que en el original
       MV los ignora sin hacer nada. Aqui igual, y sin anotarlos en el log. */
    if (!strncmp(name, "inv_", 4)) return;
    if (!strncasecmp(name, "global tag ", 11)) { gtag_set(name + 11); return; }
    static char seen[24][64]; static int ns;
    for (int i = 0; i < ns; i++) if (!strcmp(seen[i], name)) return;
    if (ns < 24) strcpy(seen[ns++], name);
    logf_("PLUGIN desconocido: %s", s);
}

static void audio_cmd(const JV *c, int kind) {
    const JV *o = jat(cpar(c), 0);
    const char *nm = jstr(jget(o, "name"), "");
    if (!nm[0]) { if (kind != AK_SE) audio_stop(kind); return; }
    audio_play(kind, nm, jint(jget(o, "volume"), 90), jint(jget(o, "pitch"), 100), jint(jget(o, "pan"), 0));
}

/* devuelve true si debe seguir ejecutando en este frame */
static bool exec_cmd(Interp *in, Frame *f) {
    const JV *c = cmd_at(f, f->pc);
    if (g_devlog && c && ccode(c) != 0) { char b[260]; devlog("EV%d%s prof%d #%d: cmd %d ind %d %s", in->evId, in->parallel ? "(par)" : "", in->depth, f->pc, ccode(c), cindent(c), jv_brief(jget(c, "parameters"), b, sizeof b)); }
    if (!c) return false;
    int code = ccode(c), ind = cindent(c);
    int8_t *br = f->br; if (ind > 31) ind = 31;
    switch (code) {
        case 0: case 108: case 408: case 401: case 505: case 655: case 404: case 412: break;
        case 101: do_message(in, f, c); break;
        case 102: do_choices(in, f, c); break;
        case 402: if (pi(c, 0) != br[ind]) skip_branch(f, ind); break;
        case 403: if (br[ind] >= 0) skip_branch(f, ind); break;
        case 111: br[ind] = eval_cond(in, c); if (!br[ind]) skip_branch(f, ind); break;
        case 411: if (br[ind]) skip_branch(f, ind); break;
        case 112: break;
        case 413: {     /* repetir: volver al 112 del mismo nivel */
            while (f->pc > 0) { f->pc--; const JV *p = cmd_at(f, f->pc); if (ccode(p) == 112 && cindent(p) == ind) break; }
            break;
        }
        case 113: {
            for (;;) { const JV *n = cmd_at(f, f->pc + 1); if (!n) break; f->pc++; if (ccode(n) == 413 && cindent(n) < ind) break; }
            break;
        }
        case 115: f->pc = jlen(f->list); return true;     /* termina solo esta lista; el evento que llamo sigue */
        case 117: {
            const JV *ce = jat(DB_COMMON, pi(c, 0));
            if (ce && in->depth < 6) {
                Frame *nf = &in->fr[in->depth++];
                nf->list = jget(ce, "list"); nf->pc = -1; memset(nf->br, 0, sizeof nf->br);
                return true;
            }
            break;
        }
        case 118: break;
        case 119: {
            const char *lab = ps(c, 0);
            for (int i = 0; i < jlen(f->list); i++) { const JV *p = cmd_at(f, i); if (ccode(p) == 118 && !strcmp(ps(p, 0), lab)) { f->pc = i; break; } }
            break;
        }
        case 121: { int a = pi(c, 0), b = pi(c, 1), v = pi(c, 2) == 0; for (int i = a; i <= b && i < MAX_SW; i++) if (i > 0 && g_sw[i] != v) { g_sw[i] = (uint8_t)v; g_refresh = 1; } break; }
        case 122: do_var(in, c); break;
        case 123: { ss_set(in->mapId, in->evId, ps(c, 0)[0] - 'A' + 1, pi(c, 1) == 0); break; }
        case 126: { int id = pi(c, 0); if (id > 0 && id < MAX_ITEMS) { int q = pi(c, 2) == 0 ? pi(c, 3) : g_var[pi(c, 3) & 2047]; g_items[id] += pi(c, 1) == 0 ? q : -q; if (g_items[id] < 0) g_items[id] = 0; g_refresh = 1; } break; }
        case 129: {
            int a = pi(c, 0);
            if (pi(c, 1) == 0) { if (!party_has(a) && g_party_n < 8) g_party[g_party_n++] = a; }
            else for (int i = 0; i < g_party_n; i++) if (g_party[i] == a) { for (int j = i; j < g_party_n - 1; j++) g_party[j] = g_party[j + 1]; g_party_n--; break; }
            g_refresh = 1;
            break;
        }
        case 201: {
            int map = pi(c, 1), x = pi(c, 2), y = pi(c, 3);
            if (pi(c, 0) == 1) { map = g_var[map & 2047]; x = g_var[x & 2047]; y = g_var[y & 2047]; }
            world_transfer(map, x, y, pi(c, 4), pi(c, 5));
            in->mode = WM_TRANSFER;
            break;
        }
        case 203: {
            Chr *ch = chr_get(pi(c, 0), in);
            int x = pi(c, 2), y = pi(c, 3);
            if (pi(c, 1) == 1) { x = g_var[x & 2047]; y = g_var[y & 2047]; }
            if (ch) {
                if (pi(c, 1) == 2) { Chr *o = chr_get(x, in); if (o) { int tx = o->x, ty = o->y; o->x = (int)ch->x; o->y = (int)ch->y; o->rx = (float)o->x; o->ry = (float)o->y; x = tx; y = ty; } }
                ch->x = x; ch->y = y; ch->rx = (float)x; ch->ry = (float)y;
                int d = pi(c, 4); if (d > 0) ch->dir = d;
            }
            break;
        }
        case 205: {
            Chr *ch = chr_get(pi(c, 0), in);
            const JV *r = jat(cpar(c), 1);
            if (ch && r) { chr_start_move(ch, r); if (jbool(jget(r, "wait"), false)) { in->mode = WM_ROUTE; in->arg = pi(c, 0); } }
            break;
        }
        case 214: { Chr *ch = chr_get(0, in); if (ch && ch != &W.pl) { ch->erased = true; g_refresh = 1; } break; }
        case 211: W.pl.transparent = pi(c, 0) == 0; break;
        case 213: { Chr *ch = chr_get(pi(c, 0), in); if (ch) { ch->balloon = pi(c, 1) * 1000 + 76; if (jbool(jat(cpar(c), 2), false)) { in->mode = WM_BALLOON; in->arg = pi(c, 0); } } break; }
        case 221: EVLOG("EV m%d.e%d: fundido a negro", in->mapId, in->evId); fx_fade(255, 24); in->mode = WM_FADE; break;
        case 222: EVLOG("EV m%d.e%d: fundido desde negro", in->mapId, in->evId); fx_fade(0, 24); in->mode = WM_FADE; break;
        case 223: { const JV *t = jat(cpar(c), 0); EVLOG("EV m%d.e%d: tono %d,%d,%d gris %d en %d fotogramas", in->mapId, in->evId, jint(jat(t, 0), 0), jint(jat(t, 1), 0), jint(jat(t, 2), 0), jint(jat(t, 3), 0), pi(c, 1)); fx_tone(jint(jat(t, 0), 0), jint(jat(t, 1), 0), jint(jat(t, 2), 0), jint(jat(t, 3), 0), pi(c, 1));
                    if (jbool(jat(cpar(c), 2), true)) { in->mode = WM_FRAMES; in->wait = pi(c, 1); } break; }
        case 225: fx_shake(pi(c, 0), pi(c, 1), pi(c, 2)); if (jbool(jat(cpar(c), 3), true)) { in->mode = WM_FRAMES; in->wait = pi(c, 2); } break;
        case 230: in->mode = WM_FRAMES; in->wait = pi(c, 0); break;
        case 231: {
            float x = (float)pi(c, 4), y = (float)pi(c, 5);
            if (pi(c, 3) == 1) { x = (float)g_var[(int)x & 2047]; y = (float)g_var[(int)y & 2047]; }
            EVLOG("EV m%d.e%d: mostrar imagen %d '%s' origen %d pos %.0f,%.0f zoom %d/%d opac %d mezcla %d", in->mapId, in->evId, pi(c, 0), ps(c, 1), pi(c, 2), x, y, pi(c, 6), pi(c, 7), pi(c, 8), pi(c, 9));
            pic_show(pi(c, 0), ps(c, 1), pi(c, 2), x, y, (float)pi(c, 6), (float)pi(c, 7), pi(c, 8), pi(c, 9));
            break;
        }
        case 232: {
            float x = (float)pi(c, 4), y = (float)pi(c, 5);
            if (pi(c, 3) == 1) { x = (float)g_var[(int)x & 2047]; y = (float)g_var[(int)y & 2047]; }
            EVLOG("EV m%d.e%d: mover imagen %d a %.0f,%.0f zoom %d/%d opac %d mezcla %d en %d fotogramas", in->mapId, in->evId, pi(c, 0), x, y, pi(c, 6), pi(c, 7), pi(c, 8), pi(c, 9), pi(c, 10));
            pic_move(pi(c, 0), pi(c, 2), x, y, (float)pi(c, 6), (float)pi(c, 7), pi(c, 8), pi(c, 9), pi(c, 10));
            if (jbool(jat(cpar(c), 11), true) && pi(c, 10) > 0) in->mode = WM_PIC;
            break;
        }
        case 235: EVLOG("EV m%d.e%d: borrar imagen %d", in->mapId, in->evId, pi(c, 0)); pic_erase(pi(c, 0)); break;
        case 241: audio_cmd(c, AK_BGM); break;
        case 242: audio_fadeout(AK_BGM, pi(c, 0)); break;
        case 245: audio_cmd(c, AK_BGS); break;
        case 246: audio_fadeout(AK_BGS, pi(c, 0)); break;
        case 249: audio_cmd(c, AK_ME); break;
        case 250: audio_cmd(c, AK_SE); break;
        case 251: audio_stop(AK_SE); break;
        case 352: scene_open(SC_SAVE); break;
        case 353: scene_open(SC_TITLE); break;
        case 354: scene_open(SC_TITLE); break;
        case 355: {
            char code_s[4096]; int n = 0;
            const char *l0 = ps(c, 0);
            n = snprintf(code_s, sizeof code_s, "%s", l0);
            for (;;) {
                const JV *nx = cmd_at(f, f->pc + 1);
                if (!nx || ccode(nx) != 655) break;
                f->pc++;
                if (n < (int)sizeof code_s - 2) n += snprintf(code_s + n, sizeof code_s - (size_t)n, "\n%s", ps(nx, 0));
            }
            SCtx sc = { in->mapId, in->evId };
            script_exec(code_s, &sc);
            break;
        }
        case 104: {      /* elegir objeto: p0 variable, p1 tipo (1 normal, 2 clave, 3 oculto A, 4 oculto B) */
            int var = pi(c, 0), ity = pi(c, 1); if (ity <= 0) ity = 2;
            const char *nm[8]; int n = 0;
            for (int id = 1; id < MAX_ITEMS && n < 8; id++) {
                if (g_items[id] <= 0) continue;
                int t = jint(jget(jat(DB_ITEMS, id), "itypeId"), 1);
                if (t != ity) continue;
                in->selIds[n] = (int16_t)id; nm[n] = item_name(id); n++;
            }
            if (n == 0) { if (var > 0 && var < MAX_VAR) { g_var[var] = 0; g_refresh = 1; } break; }
            choice_show(nm, n, -3, 0);         /* -3: siempre se puede cancelar (deja la variable a 0) */
            in->itemVar = var; in->arg = n; in->mode = WM_ITEM;
            break;
        }
        case 124: if (pi(c, 0) == 0) timer_start((pi(c, 1)) * 60); else timer_stop(); break;
        case 125: { int v = pi(c, 1) == 0 ? pi(c, 2) : g_var[pi(c, 2) & 2047]; g_gold += pi(c, 0) == 0 ? v : -v; if (g_gold < 0) g_gold = 0; if (g_gold > 99999999) g_gold = 99999999; break; }
        case 127: case 128: {    /* armas / armaduras: p0 id, p1 0 ganar 1 perder, p2 tipo, p3 valor */
            int id = pi(c, 0); if (id <= 0 || id >= MAX_ITEMS) break;
            int *arr = code == 127 ? g_weapons : g_armors;
            int q = pi(c, 2) == 0 ? pi(c, 3) : g_var[pi(c, 3) & 2047];
            arr[id] += pi(c, 1) == 0 ? q : -q; if (arr[id] < 0) arr[id] = 0; g_refresh = 1;
            break;
        }
        case 134: g_save_disabled = pi(c, 0) == 0; break;      /* acceso a guardar: 0 desactivar */
        case 135: g_menu_disabled = pi(c, 0) == 0; break;      /* acceso al menu */
        case 132: case 133: case 136: case 137: case 138: case 139: case 140: break;   /* musica de batalla, encuentros, formacion, color de ventana, vehiculos */
        case 202: case 206: case 323: break;                   /* vehiculos: el juego no tiene */
        case 204:      /* desplazar mapa: como MV, si ya se esta desplazando espera a que acabe antes de empezar */
            if (map_scrolling()) { f->pc--; in->mode = WM_SCROLL; break; }
            map_scroll(pi(c, 0), pi(c, 1), pi(c, 2));
            if (jbool(jat(cpar(c), 3), false)) in->mode = WM_SCROLL;
            break;
        case 212: {      /* mostrar animacion: p0 personaje, p1 animacion, p2 esperar */
            Chr *ch = chr_get(pi(c, 0), in);
            if (ch) { anim_start(ch, pi(c, 1)); if (jbool(jat(cpar(c), 2), false)) { in->mode = WM_ANIM; in->arg = pi(c, 0); } }
            break;
        }
        case 216: W.folHide = pi(c, 0) != 0; break;             /* seguidores: 0 = visibles */
        case 217: fol_gather(); in->mode = WM_GATHER; break;     /* reunir seguidores (espera a que lleguen) */
        case 224: { const JV *t = jat(cpar(c), 0); fx_flash(jint(jat(t, 0), 255), jint(jat(t, 1), 255), jint(jat(t, 2), 255), jint(jat(t, 3), 170), pi(c, 1));
                    if (jbool(jat(cpar(c), 2), true)) { in->mode = WM_FRAMES; in->wait = pi(c, 1); } break; }
        case 233: pic_rotate(pi(c, 0), pi(c, 1)); break;
        case 234: { const JV *t = jat(cpar(c), 1); pic_tint(pi(c, 0), jint(jat(t, 0), 0), jint(jat(t, 1), 0), jint(jat(t, 2), 0), jint(jat(t, 3), 0), pi(c, 2));
                    if (jbool(jat(cpar(c), 3), true)) { in->mode = WM_FRAMES; in->wait = pi(c, 2); } break; }
        case 236: { const char *ty = ps(c, 0); int t = !strcmp(ty, "rain") ? 1 : !strcmp(ty, "storm") ? 2 : !strcmp(ty, "snow") ? 3 : 0;
                    if (!t && jat(cpar(c), 0) && jat(cpar(c), 0)->t == J_NUM) t = pi(c, 0);
                    weather_set(t, pi(c, 1), pi(c, 2)); if (jbool(jat(cpar(c), 3), false)) { in->mode = WM_FRAMES; in->wait = pi(c, 2); } break; }
        case 243: bgm_save(); break;
        case 244: bgm_resume(); break;
        case 261: break;            /* reproducir video: la 3DS no puede (el juego no lo usa) */
        case 281: case 282: case 283: break;     /* nombre del mapa, tileset (el mapa es una imagen), fondo de batalla */
        case 284: snprintf(W.mvpar, sizeof W.mvpar, "%s", ps(c, 0)); if (W.mvpar[0]) tex_get("parallaxes", W.mvpar); break;
        case 285: {      /* informacion de una casilla: p0 variable, p1 tipo, p2 0 directo 1 variables, p3 x, p4 y */
            int x = pi(c, 3), y = pi(c, 4);
            if (pi(c, 2) == 1) { x = g_var[x & 2047]; y = g_var[y & 2047]; }
            else if (pi(c, 2) == 2) { Chr *o = chr_get(x, in); if (o) { x = o->x; y = o->y; } }
            int t = pi(c, 1), v = 0;
            if (t == 0) v = map_terrain_tag(x, y);
            else if (t == 1) { for (int i = 1; i <= W.evMax; i++) { const Chr *e = &W.ev[i]; if (e->active && !e->erased && e->x == x && e->y == y) { v = i; break; } } }
            else if (t >= 2 && t <= 5) v = map_tile_id(x, y, t - 2);
            else if (t == 6) v = (W.region && x >= 0 && y >= 0 && x < W.w && y < W.h) ? W.region[y * W.w + x] : 0;
            int var = pi(c, 0); if (var > 0 && var < MAX_VAR && g_var[var] != v) { g_var[var] = v; g_refresh = 1; }
            break;
        }
        case 301: break;            /* batalla: el juego no tiene; se sigue por la rama "ganar" */
        case 601: break;
        case 602: case 603: skip_branch(f, ind); break;
        case 604: break;
        case 302: case 605: case 303: break;      /* tienda y nombre: no existen en este juego */
        case 311: case 312: case 313: case 314: case 315: case 316: case 317: case 318: case 319: case 321: case 325: case 326: break;   /* estadisticas de combate */
        case 320: actor_set_name(pi(c, 0), ps(c, 1)); break;
        case 324: actor_set_nick(pi(c, 0), ps(c, 1)); break;
        case 331: case 332: case 333: case 334: case 335: case 336: case 337: case 339: case 340: case 342: break;   /* comandos de batalla */
        case 351: scene_open(SC_MENU); break;    /* abrir el menu (el evento sigue al cerrarlo) */
        case 103: numinput_show(pi(c, 1), (pi(c, 0) > 0 && pi(c, 0) < MAX_VAR) ? g_var[pi(c, 0)] : 0); in->numVar = pi(c, 0) > 0 ? pi(c, 0) : 0; in->mode = WM_CHOICE; in->arg = cindent(c); break;     /* entrada de numeros */
        case 322: actor_set_char(pi(c, 0), ps(c, 1), pi(c, 2)); break;      /* cambiar imagen de personaje del grupo */
        case 356: do_plugin(ps(c, 0)); break;
        default:
            if (code >= 0 && code < 512 && !g_unknown_cmds[code]) { g_unknown_cmds[code] = 1; logf_("COMANDO sin implementar: %d", code); }
            break;
    }
    return true;
}

static void interp_update_core(Interp *in);
void interp_update(Interp *in) {
    if (!in->running) return;
    interp_update_core(in);
    if (g_devlog && !in->running) devlog("EVENTO %d: termina", in->evId);
    /* Irina_VisualNovelBusts (BustAutoClear): Game_Interpreter.terminate con profundidad 0, evento de mapa y disparador
       distinto de paralelo (4) -> borra todos los retratos */
    if (!in->running && !in->parallel && in->evId > 0 && in->evId < MAX_EV && W.ev[in->evId].trigger != 4) busts_event_end();
}
static void interp_update_core(Interp *in) {
    switch (in->mode) {
        case WM_FRAMES: if (--in->wait > 0) return; break;
        case WM_MSG: if (msg_busy()) return; break;
        case WM_CHOICE: {
            if (choice_busy()) return;
            Frame *f = &in->fr[in->depth - 1];
            int ind = in->arg > 31 ? 31 : in->arg;
            if (in->numVar > 0) { g_var[in->numVar & 2047] = choice_result(); g_refresh = 1; in->numVar = 0; }      /* entrada de numeros */
            else f->br[ind] = (int8_t)choice_result();
            break;
        }
        case WM_ROUTE: { Chr *c = chr_get(in->arg, in); if (c && (c->forced.active)) return; break; }
        case WM_FADE: if (fx_busy()) return; break;
        case WM_PIC: if (pic_wait_left() > 0) return; break;
        case WM_TRANSFER: if (W.tr.pending) return; break;
        case WM_BALLOON: { Chr *c = chr_get(in->arg, in); if (c && c->balloon > 0) return; break; }
        case WM_SCROLL: if (map_scrolling()) return; break;
        case WM_ANIM: { Chr *c = chr_get(in->arg, in); if (c && anim_playing(c)) return; break; }
        case WM_GATHER: if (!fol_gathered()) return; break;
        case WM_ITEM: {
            if (choice_busy()) return;
            int r = choice_result(), v = (r >= 0 && r < in->arg && r < 8) ? in->selIds[r] : 0;
            if (in->itemVar > 0 && in->itemVar < MAX_VAR) { g_var[in->itemVar] = v; g_refresh = 1; }
            in->itemVar = 0;
            break;
        }
        default: break;
    }
    in->mode = WM_NONE;
    for (int guard = 0; guard < 4000 && in->running; guard++) {
        if (in->depth <= 0) { in->running = false; break; }
        Frame *f = &in->fr[in->depth - 1];
        f->pc++;
        if (f->pc >= jlen(f->list)) {
            in->depth--;
            if (in->depth <= 0) { in->running = false; break; }
            continue;
        }
        bool go = exec_cmd(in, &in->fr[in->depth - 1]);
        if (in->mode != WM_NONE) return;
        if (!go) break;
    }
    if (in->depth <= 0) in->running = false;
}
