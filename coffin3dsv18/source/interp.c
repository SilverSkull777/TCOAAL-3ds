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
        case 4: return jint(jat(p, 2), 0) == 0 ? party_has(jint(jat(p, 1), 0)) : false;
        case 6: { Chr *ch = chr_get(jint(jat(p, 1), 0), in); return ch && ch->dir == jint(jat(p, 2), 0); }
        case 7: return false;
        case 8: { int id = jint(jat(p, 1), 0); return id >= 0 && id < MAX_ITEMS && g_items[id] > 0; }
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
            else if (v1 == 7) val = v2 == 0 ? W.mapId : v2 == 1 ? g_party_n : v2 == 4 ? (int)(g_playframes / 60) : 0;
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
        case 103: numinput_show(pi(c, 1), (pi(c, 0) > 0 && pi(c, 0) < MAX_VAR) ? g_var[pi(c, 0)] : 0); in->numVar = pi(c, 0) > 0 ? pi(c, 0) : 0; in->mode = WM_CHOICE; in->arg = cindent(c); break;     /* entrada de numeros */
        case 322: actor_set_char(pi(c, 0), ps(c, 1), pi(c, 2)); break;      /* cambiar imagen de personaje del grupo */
        case 356: do_plugin(ps(c, 0)); break;
        default:
            if (code >= 0 && code < 512 && !g_unknown_cmds[code]) { g_unknown_cmds[code] = 1; logf_("COMANDO sin implementar: %d", code); }
            break;
    }
    return true;
}

void interp_update(Interp *in) {
    if (!in->running) return;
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
