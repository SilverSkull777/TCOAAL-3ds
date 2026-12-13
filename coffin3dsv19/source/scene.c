// Escenas: titulo, mapa, menu, guardar/cargar; dibujo del mundo
#include "tc.h"

int g_scene = SC_TITLE;
int g_opt_msgspeed = 1;
bool g_quit;

static int s_prev = SC_TITLE;        /* escena a la que volver desde guardar/cargar */
static int s_sel, s_sub, s_scroll;
static int s_toast;
static char s_toast_s[64];
#define NSLOT 5   /* 0 = auto, 1..4 = archivos */
static struct { bool ok; int map; uint32_t pf; int pn; int party[4]; } s_slot[NSLOT];
static void refresh_slots(void) { for (int i = 0; i < NSLOT; i++) s_slot[i].ok = save_peek(i, &s_slot[i].map, &s_slot[i].pf, &s_slot[i].pn, s_slot[i].party); }
static bool any_save(void) { for (int i = 0; i < NSLOT; i++) if (s_slot[i].ok) return true; return false; }

/* ============================================================ dibujo del mundo */
static void draw_chr(Chr *c, float ox, float oy) {
    if (!c->active || c->erased || c->transparent || !c->name[0] || c->hideT > 0) return;
    Tex *t = tex_get("characters", c->name);
    if (!t) return;
    bool single = false, obj = false;
    for (const char *q = c->name; *q == '!' || *q == '$'; q++) { if (*q == '$') single = true; if (*q == '!') obj = true; }
    int fw = single ? tex_w(t) / 3 : tex_w(t) / 12, fh = single ? tex_h(t) / 4 : tex_h(t) / 8;
    if (fw <= 0 || fh <= 0) return;
    int bx = single ? 0 : (c->index % 4) * 3 * fw, by = single ? 0 : (c->index / 4) * 4 * fh;
    int pat = c->pattern == 3 ? 1 : c->pattern;
    int row = c->dir == 2 ? 0 : c->dir == 4 ? 1 : c->dir == 6 ? 2 : 3;
    float x = c->rx * TILE + TILE / 2.0f - fw / 2.0f + ox;
    float y = c->ry * TILE + TILE - fh - (obj ? 0.0f : 2.0f) + oy;
    if (x > SCR_W || y > SCR_H || x + fw < 0 || y + fh < 0) return;
    if (c->flashT > 0 && c->flashD > 0) {      /* destello de una animacion (MV: el color se desvanece) */
        int k = (int)(((c->flashC >> 24) & 255) * (uint32_t)c->flashT / (uint32_t)c->flashD);
        tex_draw_xf(t, x, y, 0, 0, (float)fw, (float)fh, (float)(bx + pat * fw), (float)(by + row * fh), (float)fw, (float)fh, 0, c->opacity, false,
                    (c->flashC & 0x00FFFFFFu) | ((uint32_t)k << 24));
    } else tex_draw_sub(t, x, y, bx + pat * fw, by + row * fh, fw, fh, c->opacity, false);
    {
        Tex *bt = NULL; int id = 0, fr = 7;
        if (c->balloon > 0) {
            id = c->balloon / 1000; if (id < 1 || id > BALLOON_ROWS) id = 1;
            int d = c->balloon % 1000;                         /* cuenta atras 75..1, como Sprite_Balloon de MV */
            int idx = d < 12 ? 0 : (d - 12) / 8;
            fr = 7 - idx; if (fr < 0) fr = 0; if (fr > 7) fr = 7;
        } else if (c == &W.pl && g_scene == SC_MAP && world_action_hint()) {
            id = 15; fr = (int)((g_frames / 6) % 8);          /* el ojo se queda mientras haya algo que examinar */
        }
        if (id > 0) bt = tex_get("system", SYS_BALLOON);
        if (bt && tex_w(bt) >= 8 && tex_h(bt) >= BALLOON_ROWS) {
            int cw = tex_w(bt) / 8, ch = tex_h(bt) / BALLOON_ROWS;   /* 8 cuadros x 15 filas, sea cual sea la escala */
            tex_draw_sub(bt, x + fw / 2.0f - cw / 2.0f, y - ch + 2, fr * cw, (id - 1) * ch, cw, ch, 255, false);
        }
    }
}

static Chr *zlist[MAX_EV + 2];
static int zkey[MAX_EV + 2];

/* 3D suave: el suelo queda un poco detras de la pantalla, los personajes se adelantan segun lo bajo que pisan
   (hasta ~1.5 px por ojo con el control 3D al maximo) y la capa superior (techos, copas) sale un poco mas.
   Sin inclinar el suelo en tiras: eso rompia los bordes verticales y todo se veia "grueso". */
#define D_GROUND (-1.0f)
#define D_UPPER  (-1.0f)
static float depth_chr(float y) { float t = y / (float)SCR_H; if (t < 0) t = 0; if (t > 1) t = 1; return -1.0f + 0.8f * t; }
static void draw_tilted(Tex *g, float ox, float oy, float extra, int alpha) {
    gfx_depth(extra);
    tex_draw(g, ox, oy, alpha, false);
    gfx_depth(0);
}

/* La intro del primer arranque (el mapa inicial del juego, con autorun que solo pone imagenes) no debe dibujar personajes: en el
   original solo se ven las imagenes y aqui se veia al jugador detras (log: grupo de 1, jugador no transparente). Se activa al
   empezar partida nueva y se apaga solo en cuanto el juego cambia de mapa o se carga una partida. */
static bool s_introHide;
static bool chars_hidden(void) {
    if (!s_introHide) return false;
    if (W.mapId != jint(jget(DB_SYSTEM, "startMapId"), 1)) { s_introHide = false; return false; }
    return true;
}

static void draw_world(void) {
    float ox = -W.camx + fx_shake_x(), oy = -W.camy;
    const bool hide = chars_hidden();
    if (W.ground[0]) { Tex *g = tex_get("parallaxes", W.ground); if (g) draw_tilted(g, ox, oy, D_GROUND, 255); }
    else if (W.mvpar[0]) {       /* parallax normal de MV (solo si el mapa no tiene suelo por etiqueta) */
        Tex *g = tex_get("parallaxes", W.mvpar);
        if (g) {
            const JV *m = W.map;
            bool zero = W.mvpar[0] == '!';
            bool lx = jbool(jget(m, "parallaxLoopX"), false), ly = jbool(jget(m, "parallaxLoopY"), false);
            float gw = (float)tex_w(g), gh = (float)tex_h(g);
            /* MV: con '!' va pegado al mapa; en bucle se mueve a la mitad; si no, queda fijo en la pantalla */
            float px = zero ? ox : lx ? -fmodf(W.camx / 2.0f, gw) : 0, py = zero ? oy : ly ? -fmodf(W.camy / 2.0f, gh) : 0;
            gfx_depth(D_GROUND);
            if (gw > 4 && gh > 4 && (lx || ly) && !zero) {
                if (px > 0) px -= gw;
                if (py > 0) py -= gh;
                for (float yy = py; yy < SCR_H; yy += gh) { for (float xx = px; xx < SCR_W; xx += gw) { tex_draw(g, xx, yy, 255, false); if (!lx) break; } if (!ly) break; }
            } else tex_draw(g, px, py, 255, false);
            gfx_depth(0);
        }
    }
    int n = 0;
    for (int i = 1; i <= W.evMax; i++) {
        Chr *c = &W.ev[i];
        if (hide || !c->active || c->erased || c->transparent || !c->name[0]) continue;
        zlist[n] = c; zkey[n] = (c->prio == 0 ? 0 : c->prio == 1 ? 3 : 5) * 100000 + (int)(c->ry * 100.0f) + 1; n++;
    }
    for (int i = 0; i < W.nfol; i++) { Chr *f = &W.fol[i]; if (!hide && f->name[0] && !f->transparent) { zlist[n] = f; zkey[n] = 3 * 100000 + (int)(f->ry * 100.0f) - 1 - i; n++; } }
    if (!hide && W.pl.active && !W.pl.transparent) { zlist[n] = &W.pl; zkey[n] = 3 * 100000 + (int)(W.pl.ry * 100.0f); n++; }
    for (int i = 1; i < n; i++) {
        Chr *c = zlist[i]; int k = zkey[i], j = i - 1;
        while (j >= 0 && zkey[j] > k) { zlist[j + 1] = zlist[j]; zkey[j + 1] = zkey[j]; j--; }
        zlist[j + 1] = c; zkey[j + 1] = k;
    }
    bool parDone = false;
    for (int i = 0; i < n; i++) {
        if (!parDone && zkey[i] >= 5 * 100000) { parDone = true; if (W.par[0]) { Tex *p = tex_get("parallaxes", W.par); if (p) draw_tilted(p, ox, oy, D_UPPER, g_par_op);     /* capa "par": OrangeOverlay la ata al interruptor 3 */ } }
        gfx_depth(depth_chr(zlist[i]->ry * TILE + TILE + oy));
        draw_chr(zlist[i], ox, oy);
    }
    gfx_depth(0);
    if (!parDone && W.par[0]) { Tex *p = tex_get("parallaxes", W.par); if (p) draw_tilted(p, ox, oy, D_UPPER, g_par_op);     /* capa "par": OrangeOverlay la ata al interruptor 3 */ }
    gfx_depth(0.5f);
    anim_draw(ox, oy);          /* animaciones (comando 212) encima de los personajes */
    gfx_depth(0);
}

/* ============================================================ utilidades de menu */
#define WHITE RGBA(255, 255, 255, 255)
static int s_opt;
static void panel(float x, float y, float w, float h) { ui_panel(x, y, w, h); }
static void row(float x, float y, float w, bool sel, const char *s, uint32_t col) {
    if (sel) ui_hilite(x, y, w, LH + 1);
    gfx_text(x + 6, y, TS, col, s);
}
/* ---- pantalla tactil: solo cuando los menus estan en la pantalla de abajo (modo "Menus y dialogos abajo") ---- */
static bool tap_rect(float x, float y, float w, float h) {
    return g_bottom_mode == 1 && g_tdown && (float)g_tx >= x && (float)g_tx < x + w && (float)g_ty >= y && (float)g_ty < y + h;
}
static int tap_row(float x, float y, float w, float rh, int n) {      /* fila tocada (0..n-1) o -1 */
    for (int i = 0; i < n; i++) if (tap_rect(x, y + (float)i * rh, w, rh)) return i;
    return -1;
}
static bool tap_any(void) { return g_bottom_mode == 1 && g_tdown; }
#define TITLE_RH (LH + 6)
#define TITLE_PW 168.0f
#define TITLE_PH (6 * TITLE_RH + 10)
#define TITLE_PX ((320 - TITLE_PW) / 2)
#define TITLE_PY (240 - TITLE_PH - 12)
#define PAUSE_RH (LH + 4)
#define PAUSE_PW 140.0f
#define PAUSE_PH (7 * PAUSE_RH + 10)
#define PAUSE_PX ((320 - PAUSE_PW) / 2)
#define PAUSE_PY ((240 - PAUSE_PH) / 2)

static void toast(const char *s) { snprintf(s_toast_s, sizeof s_toast_s, "%s", s); s_toast = 90; }

/* options.dat: volumen musica, volumen SE, modo pantalla de abajo, 4o byte = 1 (el modo ya lo guarda esta version). Los archivos
   antiguos de 3 bytes guardaban el modo 0 por defecto sin que nadie lo eligiera, asi que se ignora y vale el modo por defecto (2 pantallas). */
static void save_options(void) { FILE *f = fopen(ROOT "options.dat", "wb"); if (f) { unsigned char b[5] = { (unsigned char)g_vol_music, (unsigned char)g_vol_se, (unsigned char)(g_bottom_mode == 1 ? 1 : 0), 1, (unsigned char)(g_devlog ? 1 : 0) }; fwrite(b, 1, 5, f); fclose(f); } }
static void load_options(void) {
    FILE *f = fopen(ROOT "options.dat", "rb");
    if (f) {
        unsigned char b[5] = { 0, 0, 1, 0, 0 };
        size_t n = fread(b, 1, 5, f);
        if (n >= 2) audio_set_volume(b[0], b[1]);
        if (n >= 4) g_bottom_mode = b[2] == 1 ? 1 : 0;
        if (n >= 5 && b[4] == 1) devlog_set(true);
        fclose(f);
    }
}

static void reset_runtime(void) {
    interp_stop(&g_main);
    pics_clear(); fx_reset(); extra_reset();
    busts_reset();
    audio_stop(AK_BGM); audio_stop(AK_BGS); audio_stop(AK_ME); audio_stop(AK_SE);
}

static void new_game(void) {
    reset_runtime();
    state_reset();
    overlay_quick_start();
    world_set_start(jint(jget(DB_SYSTEM, "startMapId"), 1), jint(jget(DB_SYSTEM, "startX"), 0), jint(jget(DB_SYSTEM, "startY"), 0), 0);
    W.pl.transparent = jbool(jget(DB_SYSTEM, "optTransparent"), false);      /* el jugador empieza invisible si el juego lo pide */
    s_introHide = true;
    g_scene = SC_MAP;
}

static void play_title_bgm(void) {
    const JV *b = jget(DB_SYSTEM, "titleBgm");
    const char *n = jstr(jget(b, "name"), "");
    if (n[0]) audio_play(AK_BGM, n, jint(jget(b, "volume"), 90), jint(jget(b, "pitch"), 100), 0);
}

static int s_openT, s_closing;   /* animacion de apertura (0..8), cierre, parpadeo de seleccion */
#define OPEN_N 5
static const char *title_item(int i);
static const char *menu_item(int i);

/* Pantalla de carga: todo lo que el menu y el titulo necesitan se carga UNA vez al arrancar y se fija (sin esto el fondo de abajo (CC) se
   liberaba tras ~25 s sin usarlo y volvia a leerse de la SD cada vez que se abria el menu). tick(%) pinta la barra de progreso. */
void scene_preload(void (*tick)(float)) {
    #define STEP(p) do { if (tick) tick(p); } while (0)
    tex_pin(tex_get("titles1", "CC"));                      STEP(45);
    tex_pin(tex_get("system", SYS_WINDOW));                 STEP(55);
    tex_pin(tex_get("system", SYS_BALLOON));                STEP(65);
    { const char *t1 = jstr(jget(DB_SYSTEM, "title1Name"), ""), *t2 = jstr(jget(DB_SYSTEM, "title2Name"), "");
      if (t1[0]) tex_get("titles1", t1);
      if (t2[0]) tex_get("titles2", t2); }                  STEP(75);
    for (int i = 0; i < 6; i++) { audio_preload_se(jstr(jget(jat(jget(DB_SYSTEM, "sounds"), i), "name"), "")); }
    STEP(80);
    audio_preload_used(tick, 80, 95);
    for (int i = 0; i < 6; i++) { (void)title_item(i); }
    for (int i = 0; i < 7; i++) { (void)menu_item(i); }
    STEP(98);
    #undef STEP
}

void scene_init(void) { load_options(); refresh_slots(); g_scene = SC_TITLE; s_sel = 0; s_sub = 0; s_openT = 0; s_closing = 0; play_title_bgm(); }

void scene_open(int sc) {
    devlog("ESCENA: %d -> %d (0 titulo, 1 mapa, 2 menu, 3 guardar, 4 cargar)", g_scene, sc);
    if (sc == SC_TITLE) { reset_runtime(); refresh_slots(); g_scene = SC_TITLE; s_sel = 0; s_sub = 0; s_openT = 0; s_closing = 0; fx_fade(0, 0); play_title_bgm(); return; }
    if (sc == SC_MENU) { s_openT = 0; s_closing = 0; }
    if (sc == SC_SAVE || sc == SC_LOAD) { s_prev = g_scene; refresh_slots(); }
    g_scene = sc; s_sel = 0; s_sub = 0; s_scroll = 0;
}

/* ============================================================ actualizacion */
static int nav(int n, int *sel) {
    if (n <= 0) return 0;
    if (in_down & BTN_UP) { *sel = (*sel + n - 1) % n; ui_se(0); }
    if (in_down & BTN_DOWN) { *sel = (*sel + 1) % n; ui_se(0); }
    return n;
}

static int owned_items(int *ids, int max) {
    int n = 0;
    for (int i = 1; i < MAX_ITEMS && n < max; i++) if (g_items[i] > 0) ids[n++] = i;
    return n;
}

/* pantalla de opciones; devuelve true al cerrarla */
static bool s_botpop; static int s_botsel;
static bool options_update(void) {
    if (s_botpop) {      /* ventanita "Pantalla de abajo": rendimiento / cuadros de dialogo */
        { int t = tap_row(68, 117, 184, 16, 2);
          if (t >= 0) { s_botsel = t; in_down |= BTN_OK; }
          else if (tap_any() && !tap_rect(64, 96, 192, 56)) in_down |= BTN_CANCEL; }
        nav(2, &s_botsel);
        if (in_down & BTN_OK) { g_bottom_mode = s_botsel; s_botpop = false; save_options(); ui_se(0); }
        else if (in_down & BTN_CANCEL) { s_botpop = false; ui_se(2); }
        return false;
    }
    { int t = tap_row(54, 92, 212, 16, 5);           /* tocar una fila; en los volumenes, izquierda = menos y derecha = mas */
      if (t >= 0) {
          s_opt = t;
          if (t < 2) in_down |= (g_tx < 160) ? BTN_LEFT : BTN_RIGHT; else in_down |= BTN_OK;
      } else if (tap_any() && !tap_rect(50, 70, 220, 114)) in_down |= BTN_CANCEL; }
    nav(5, &s_opt);
    int d = (in_down & BTN_RIGHT) ? 10 : (in_down & BTN_LEFT) ? -10 : 0;
    if (d && s_opt == 0) { audio_set_volume(g_vol_music + d, g_vol_se); ui_se(0); }
    if (d && s_opt == 1) { audio_set_volume(g_vol_music, g_vol_se + d); ui_se(0); }
    if ((in_down & BTN_OK) && s_opt == 2) { s_botpop = true; s_botsel = g_bottom_mode; ui_se(0); return false; }
    if (s_opt == 3 && (in_down & (BTN_OK | BTN_LEFT | BTN_RIGHT))) {     /* Dev log: devlog.txt con todo detalle */
        devlog_set(!g_devlog); save_options(); ui_se(0);
        toast(g_devlog ? "Dev log: ON (devlog.txt)" : "Dev log: OFF");
        return false;
    }
    if ((in_down & BTN_CANCEL) || ((in_down & BTN_OK) && s_opt == 4)) { save_options(); ui_se(2); return true; }
    return false;
}
static void options_draw(float ox) {
    panel(90 + ox, 70, 220, 114);
    gfx_text(100 + ox, 75, TS, RGBA(255, 255, 160, 255), tr("Options|Settings"));
    char b[64];
    snprintf(b, sizeof b, "%s:  < %d%% >", tr("Music Volume|BGM Volume|Music"), g_vol_music); row(94 + ox, 92, 212, s_opt == 0, b, WHITE);
    snprintf(b, sizeof b, "%s:  < %d%% >", tr("Effects Volume|SE Volume|Sound Effects Volume"), g_vol_se); row(94 + ox, 108, 212, s_opt == 1, b, WHITE);
    snprintf(b, sizeof b, "%s:  %s", tr("Bottom Screen"), g_bottom_mode ? tr("Menus and dialogs") : tr("Performance")); row(94 + ox, 124, 212, s_opt == 2, b, WHITE);
    snprintf(b, sizeof b, "Dev log:  %s", g_devlog ? "ON" : "OFF"); row(94 + ox, 140, 212, s_opt == 3, b, g_devlog ? RGBA(255, 220, 120, 255) : WHITE);
    row(94 + ox, 156, 212, s_opt == 4, tr("Back|Return"), WHITE);
    if (s_botpop) {
        panel(104 + ox, 96, 192, 56);
        gfx_text(114 + ox, 100, TS, RGBA(255, 255, 160, 255), tr("Bottom Screen"));
        row(108 + ox, 117, 184, s_botsel == 0, tr("Performance"), WHITE);
        row(108 + ox, 133, 184, s_botsel == 1, tr("Menus and dialogs"), WHITE);
    }
}

static const char *TITLE_ICONS[6] = { ICO_STAR, ICO_PLAY, ICO_GEAR, ICO_CHAT, ICO_BOOK, ICO_POWER };
static const char *title_item(int i) {
    static const char *K[6] = { "New Game|Start Game|Start", "Continue|Load Game", "Options|Settings", "Language", "Credits", "Quit|Exit|Game End|Exit Game|Quit Game" };
    return tr(K[i]);
}
/* "Idioma": muestra el idioma del texto convertido (se cambia reconvirtiendo con otro mod de idioma) */
static void toast_language(void) { char lb[64]; snprintf(lb, sizeof lb, "%s: %s", tr("Language"), text_language()); toast(lb); }

static void title_action(void) {
    switch (s_sel) {
        case 0: new_game(); break;
        case 1: scene_open(SC_LOAD); break;
        case 2: s_sub = 1; s_opt = 0; break;
        case 3: toast_language(); break;
        case 4: s_sub = 2; break;
        default: g_quit = true;
    }
}

void scene_update(void) {
    switch (g_scene) {
    case SC_TITLE: {
        ui_update();
        if (s_sub == 1) { if (options_update()) s_sub = 0; break; }
        if (s_sub == 2) { if ((in_down & (BTN_OK | BTN_CANCEL)) || tap_any()) { ui_se(2); s_sub = 0; } break; }
        if (s_openT < OPEN_N) { s_openT++; break; }
        nav(6, &s_sel);
        { int t = tap_row(TITLE_PX + 4, TITLE_PY + 5, TITLE_PW - 8, TITLE_RH, 6); if (t >= 0) { s_sel = t; in_down |= BTN_OK; } }
        if (in_down & BTN_OK) {
            if (s_sel == 1 && !any_save()) ui_se(3);
            else { ui_se(1); title_action(); }
        }
        break;
    }
    case SC_MAP: {
        ui_update();
        bool idle = !msg_busy() && !choice_busy() && !g_main.running && !W.tr.pending;
        world_update(!msg_busy());
        g_playframes++;
        {   /* Si el jugador tiene el control, no hay evento ni transferencia en curso y la pantalla sigue
               totalmente tapada (negro/tono/imagen opaca) durante 4 s, algo dejo el fundido sin cerrar
               (era el "se queda en negro al salir del cuarto de seguridad"): se destapa y se anota en el log. */
            static int blackT;
            if (idle && !g_main.running && !W.tr.pending && !fx_busy() && ui_blackout()) {
                if (++blackT == 240) { logf_("PANTALLA tapada sin evento (mapa %d): se destapa", W.mapId); ui_unblack(); blackT = 0; }
            } else blackT = 0;
        }
        if (idle && !g_menu_disabled && (in_down & (BTN_MENU | BTN_CANCEL)) && g_scene == SC_MAP) { ui_se(1); scene_open(SC_MENU); }
        break;
    }
    case SC_MENU: {
        if (s_closing) { if (--s_openT <= 0) { s_openT = 0; s_closing = 0; g_scene = SC_MAP; } break; }
        if (s_openT < OPEN_N) { s_openT++; break; }
        if (s_sub == 0) {
            nav(7, &s_sel);
            { int t = tap_row(PAUSE_PX + 4, PAUSE_PY + 5, PAUSE_PW - 8, PAUSE_RH, 7);
              if (t >= 0) { s_sel = t; in_down |= BTN_OK; }
              else if (tap_any() && !tap_rect(PAUSE_PX, PAUSE_PY, PAUSE_PW, PAUSE_PH)) in_down |= BTN_CANCEL; }
            if (in_down & (BTN_CANCEL | BTN_MENU)) { ui_se(2); s_closing = 1; break; }
            if (in_down & BTN_OK) {
                ui_se(1);
                switch (s_sel) {
                    case 0: s_sub = 1; s_scroll = 0; break;
                    case 1: s_sub = 2; s_opt = 0; break;
                    case 2: toast_language(); break;
                    case 3: s_sub = 3; break;
                    case 4: if (g_save_disabled) { ui_se(3); toast(tr("Can't save here")); } else scene_open(SC_SAVE); break;
                    case 5: scene_open(SC_LOAD); break;
                    default: scene_open(SC_TITLE);
                }
            }
        } else if (s_sub == 2) {
            if (options_update()) s_sub = 0;
        } else if (s_sub == 3) {
            if ((in_down & (BTN_OK | BTN_CANCEL | BTN_MENU)) || tap_any()) { ui_se(2); s_sub = 0; }
        } else {
            int ids[MAX_ITEMS]; int n = owned_items(ids, MAX_ITEMS);
            if (n > 0) nav(n, &s_scroll);
            if (tap_any()) {        /* tocar un objeto lo selecciona; tocar la pestaña "Objetos" vuelve */
                const float yc = 64, hc = SCR_H - 66;
                int vis = (int)((hc - 12) / (float)(LH + 2)); if (vis < 1) vis = 1;
                int first = s_scroll < vis ? 0 : s_scroll - vis + 1;
                int t = tap_row(6, yc + 6, 308, LH + 2, vis);
                if (t >= 0 && first + t < n) { s_scroll = first + t; ui_se(0); }
                else if (tap_rect(2, 40, 316, 22)) in_down |= BTN_CANCEL;
            }
            if (in_down & BTN_CANCEL) { ui_se(2); s_sub = 0; }
        }
        break;
    }
    case SC_SAVE: {
        nav(4, &s_sel);
        { int t = tap_row(4, 29, 312, 41, 4); if (t >= 0) { s_sel = t; in_down |= BTN_OK; } else if (tap_rect(0, 0, 320, 22)) in_down |= BTN_CANCEL; }
        if (in_down & BTN_CANCEL) { ui_se(2); g_scene = s_prev == SC_TITLE ? SC_TITLE : SC_MAP; if (s_prev == SC_MENU) { g_scene = SC_MENU; s_sel = 4; } break; }
        if (in_down & BTN_OK) {
            if (save_game(s_sel + 1)) { refresh_slots(); ui_se(1); toast(tr("Game saved")); } else { ui_se(3); toast(tr("Error saving")); }
        }
        break;
    }
    case SC_LOAD: {
        nav(NSLOT, &s_sel);
        { int t = tap_row(4, 29, 312, 41, NSLOT); if (t >= 0) { s_sel = t; in_down |= BTN_OK; } else if (tap_rect(0, 0, 320, 22)) in_down |= BTN_CANCEL; }
        if (in_down & BTN_CANCEL) { ui_se(2); g_scene = s_prev == SC_MENU ? SC_MENU : s_prev == SC_MAP ? SC_MAP : SC_TITLE; if (s_prev == SC_MENU) s_sel = 5; break; }
        if (in_down & BTN_OK) {
            if (!s_slot[s_sel].ok) { ui_se(3); break; }
            reset_runtime();
            if (load_game(s_sel)) { s_introHide = false; ui_se(1); g_scene = SC_MAP; } else { ui_se(3); toast(tr("Error loading")); }
        }
        break;
    }
    }
    if (s_toast > 0) s_toast--;
}

/* ============================================================ dibujo */
#define PALC(n) ((n) == 1 ? RGBA(134, 211, 122, 255) : RGBA(255, 255, 255, 255))
static void draw_actor_face(int actor, float x, float y, float hpx) {
    if (actor <= 0) return;
    const char *nm = actor_char_name(actor);
    Tex *t = tex_get("characters", nm);
    if (!t) return;
    bool single = false;
    for (const char *q = nm; *q == '!' || *q == '$'; q++) if (*q == '$') single = true;
    int fw = single ? tex_w(t) / 3 : tex_w(t) / 12, fh = single ? tex_h(t) / 4 : tex_h(t) / 8;
    if (fw <= 0 || fh <= 0) return;
    int idx = actor_char_index(actor);
    int bx = single ? 0 : (idx % 4) * 3 * fw, by = single ? 0 : (idx / 4) * 4 * fh;
    float sc = hpx / (float)fh;
    tex_blit(t, x, y, fw * sc, hpx, (float)(bx + fw), (float)by, (float)fw, (float)fh, 255, 0);
}
static bool open_done(void) { return s_openT >= OPEN_N && !s_closing; }
static void anim_panel(float x, float y, float w, float h) {
    if (s_openT <= 0) return;
    float hh = h * (float)s_openT / OPEN_N; if (hh < 16) hh = 16;
    ui_panel(x, y + (h - hh) / 2, w, hh);
}
static void draw_icon(const char *h, float x, float y) { ui_icon(h, x, y + 1); }

static void draw_title_bg(void) {
    const char *tn = jstr(jget(DB_SYSTEM, "title1Name"), "");
    Tex *t = tex_get("titles1", tn);
    if (!t) return;
    if (gfx_stereo_on()) tex_draw_ex(t, -4, VY, SCR_W + 8, SCR_H - 2 * VY, 255, false);   /* un poco mas ancha: en 3D se desplaza */
    else tex_draw_ex(t, 0, VY, SCR_W, SCR_H - 2 * VY, 255, false);
}
#define UI_D 2.0f      /* menus y opciones salen de la pantalla; el fondo/imagenes quedan detras */

static const char *menu_item(int i) {
    static const char *K[7] = { "Items|Item|Inventory", "Options|Settings", "Language", "Controls|Controllers", "Save|Save Game", "Load|Load Game", "Quit|Exit|Game End|Exit Game|Quit Game" };
    return tr(K[i]);
}

static void credits_draw(float ox) {
    panel(50 + ox, 60, 300, 100);
    gfx_text(60 + ox, 66, TS, RGBA(255, 255, 160, 255), tr("Credits"));
    { char cb[96]; snprintf(cb, sizeof cb, "%s - Nemlei", tr("The Coffin of Andy and Leyley")); gfx_text(60 + ox, 86, TS, WHITE, cb); }
    { char cb[64]; snprintf(cb, sizeof cb, "%s: SilverSkull777", tr("3DS port by")); gfx_text(60 + ox, 102, TS, WHITE, cb); }
    gfx_text(60 + ox, 118, TS, RGBA(190, 190, 190, 255), tr("Personal use. Do not distribute."));
}
static void controls_draw(float ox) {
    panel(40 + ox, 40, 320, 160);
    gfx_text(52 + ox, 46, TS, RGBA(255, 255, 160, 255), tr("Controls|Controllers"));
    gfx_text(52 + ox, 68, TS, WHITE, tr("D-Pad / Circle Pad:  move and choose"));
    gfx_text(52 + ox, 84, TS, WHITE, tr("A:  accept / talk / examine"));
    gfx_text(52 + ox, 100, TS, WHITE, tr("B:  cancel / open menu"));
    gfx_text(52 + ox, 116, TS, WHITE, tr("X or START:  menu"));
    gfx_text(52 + ox, 132, TS, WHITE, tr("Y or L (hold):  run"));
    gfx_text(52 + ox, 148, TS, WHITE, tr("R (hold):  skip text"));
}
/* lista de objetos como en el original: arriba la descripcion, en medio la pestana "Objetos", abajo la lista */
static void items_draw(float x0, float w) {
    int ids[MAX_ITEMS]; int n = owned_items(ids, MAX_ITEMS);
    const float H = SCR_H, ya = 2, ha = 36, yb = 40, hb = 22, yc = 64, hc = H - 66;
    panel(x0, ya, w, ha);
    panel(x0, yb, w, hb);
    panel(x0, yc, w, hc);
    ui_hilite(x0 + 4, yb + 4, w - 8, hb - 8);
    const char *tab = tr("Items|Item|Inventory");
    gfx_text(x0 + (w - gfx_text_w(tab, TS)) / 2, yb + (hb - LH) / 2, TS, WHITE, tab);
    if (n == 0) { gfx_text(x0 + 14, yc + 8, TS, RGBA(200, 200, 200, 255), tr("(no items)")); return; }
    if (s_scroll >= n) s_scroll = n - 1;
    int vis = (int)((hc - 12) / (float)(LH + 2)); if (vis < 1) vis = 1;
    int first = s_scroll < vis ? 0 : s_scroll - vis + 1;
    for (int k = 0; k < vis && first + k < n; k++) {
        int id = ids[first + k];
        float ry = yc + 6 + (float)(k * (LH + 2));
        bool sel = first + k == s_scroll;
        if (sel) ui_hilite(x0 + 4, ry - 1, w - 8, LH + 2);
        uint32_t col = sel ? WHITE : RGBA(190, 190, 180, 255);
        gfx_text(x0 + 16, ry, TS, col, item_name(id));
        char cnt[16]; snprintf(cnt, sizeof cnt, "×%d", g_items[id]);
        gfx_text(x0 + w - 12 - gfx_text_w(cnt, TS), ry, TS, col, cnt);
    }
    char desc[512], raw[512];
    snprintf(raw, sizeof raw, "%s", jstr(jget(jat(DB_ITEMS, ids[s_scroll]), "description"), ""));
    resolve_text(raw, desc, sizeof desc);
    { const char *ld = label_loose(desc); if (ld && !strncmp(desc, "label", 5)) snprintf(desc, sizeof desc, "%s", ld); }   /* "label xxxx" sin traducir */
    char *line = desc; int ly = (int)ya + 6;
    while (*line && ly < (int)(ya + ha - LH)) {
        char *e = strchr(line, '\n'); char tmp[160]; size_t l = e ? (size_t)(e - line) : strlen(line); if (l > 150) l = 150;
        memcpy(tmp, line, l); tmp[l] = 0;
        while (l > 1 && gfx_text_w(tmp, TS) > w - 24) { l--; while (l > 1 && ((unsigned char)tmp[l] & 0xC0) == 0x80) l--; tmp[l] = 0; }
        gfx_text(x0 + 12, (float)ly, TS, RGBA(225, 225, 215, 255), tmp);
        ly += LH; if (!e) break; line = e + 1;
    }
}
static void saveload_draw(float sw) {
    bool save = g_scene == SC_SAVE;
    int n = save ? NSLOT - 1 : NSLOT;
    panel(0, 0, sw, 22);
    gfx_text(8, 4, TS, WHITE, save ? tr("Which file do you want to save to?") : tr("Which file do you want to load?"));
    panel(0, 24, sw, SCR_H - 24);
    for (int i = 0; i < n; i++) {
        int slot = save ? i + 1 : i;
        float ry = 29 + (float)(i * 41);
        if (i == s_sel) ui_hilite(4, ry, sw - 8, 40);
        char lab[24];
        if (slot == 0) snprintf(lab, sizeof lab, "%s 1", tr("Auto")); else snprintf(lab, sizeof lab, "%s %d", tr("File"), slot);
        gfx_text(10, ry + 2, TS, slot == 0 ? PALC(1) : WHITE, lab);
        if (!s_slot[slot].ok) continue;
        { char tb2[96]; snprintf(tb2, sizeof tb2, "%s v3.0.9", tr("The Coffin of Andy and Leyley")); gfx_text(76, ry + 2, TS, WHITE, tb2); }
        for (int k = 0; k < s_slot[slot].pn; k++) draw_actor_face(s_slot[slot].party[k], 80 + (float)(k * 24), ry + 16, 22);
        unsigned long sec = s_slot[slot].pf / 60;
        char tb[16]; snprintf(tb, sizeof tb, "%02lu:%02lu:%02lu", sec / 3600, (sec / 60) % 60, sec % 60);
        gfx_text(sw - 8 - gfx_text_w(tb, TS), ry + 24, TS, WHITE, tb);
    }
}

/* Pantalla de carga del juego: fondo negro y el "LOADING..." abajo a la derecha. La usa el cambio de sala y la carga inicial, asi que
   salen identicas. La imagen queda fijada en memoria para que no haya que releerla de la SD en cada cambio de sala. */
void scene_draw_loading(void) {
    gfx_depth(0);
    gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 255));
    Tex *lt = tex_get("system", SYS_LOADING);
    if (lt) { tex_pin(lt); tex_draw(lt, SCR_W - (float)tex_w(lt) - 8, SCR_H - (float)tex_h(lt) - 8, 255, false); }
}

void scene_render(void) {
    const bool bm = g_bottom_mode == 1;      /* modo "Menus y dialogos abajo": los menus no se dibujan arriba */
    switch (g_scene) {
    case SC_TITLE: {
        gfx_depth(-2.0f);
        draw_title_bg();
        gfx_depth(UI_D);
        if (!bm) {
            if (s_sub == 2) {
                gfx_depth(0);
                gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 150));
                gfx_depth(UI_D);
                credits_draw(0);
                break;
            }
            anim_panel(132, 112, 136, 6 * (LH + 2) + 8);
            for (int i = 0; i < 6 && open_done(); i++) {
                float ry = 116 + (float)(i * (LH + 2));
                if (i == s_sel && s_sub == 0) ui_hilite(136, ry, 128, LH + 1);
                draw_icon(TITLE_ICONS[i], 140, ry);
                gfx_text(158, ry, TS, WHITE, title_item(i));
            }
            if (s_sub == 1) options_draw(0);
        }
        ui_draw_pre();
        break;
    }
    case SC_MAP:
        draw_world();
        ui_draw_pre();
        ui_draw_post();
        gfx_depth(0);
        if (W.tr.pending && W.tr.phase == 2) scene_draw_loading();
        break;
    case SC_MENU: {
        draw_world();
        if (bm) break;
        gfx_depth(0);
        gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 130 * s_openT / OPEN_N));
        gfx_depth(UI_D);
        if (s_sub == 0) {
            const float pw = 112, ph = 7 * (LH + 2) + 10, px = (SCR_W - pw) / 2, py = (SCR_H - ph) / 2;
            anim_panel(px, py, pw, ph);
            for (int i = 0; i < 7 && open_done(); i++) {
                float ry = py + 5 + (float)(i * (LH + 2));
                if (i == s_sel) ui_hilite(px + 4, ry, pw - 8, LH + 1);
                gfx_text(px + 11, ry, TS, i == 4 && g_save_disabled ? RGBA(130, 130, 130, 255) : WHITE, menu_item(i));
            }
        }
        if (s_sub == 2) options_draw(0);
        if (s_sub == 3) controls_draw(0);
        if (s_sub == 1) items_draw(2, 396);
        break;
    }
    case SC_SAVE: case SC_LOAD: {
        if (s_prev == SC_TITLE) { gfx_depth(-2.0f); draw_title_bg(); } else draw_world();
        if (bm) break;
        gfx_depth(0);
        gfx_rect(0, 0, SCR_W, SCR_H, RGBA(0, 0, 0, 150));
        gfx_depth(UI_D);
        saveload_draw(SCR_W);
        break;
    }
    }
    if (s_toast > 0 && !bm) {
        gfx_depth(UI_D);
        float w = gfx_text_w(s_toast_s, TS) + 20;
        panel((SCR_W - w) / 2, 200, w, LH + 8);
        gfx_text((SCR_W - w) / 2 + 10, 204, TS, WHITE, s_toast_s);
    }
}

/* ------------------------------------------------------------ pantalla de abajo (320x240), modo "Menus y dialogos abajo":
   menu principal, pausa, opciones, guardar/cargar... con CC (img/titles1/CC.t3x) de fondo en el menu principal.
   Los cuadros de dialogo los dibuja despues ui_draw_bottom(). */
static void bottom_bg(int cc_alpha) {
    gfx_depth(0);
    gfx_rect(0, 0, 320, 240, RGBA(0, 0, 0, 255));
    Tex *t = tex_get("titles1", "CC");
    if (t && cc_alpha > 0) tex_draw_ex(t, 0, 0, 320, 240, cc_alpha, false);
}
void scene_render_bottom(void) {
    switch (g_scene) {
    case SC_TITLE: {
        bottom_bg(255);
        if (s_sub == 2) { credits_draw(-40); break; }
        const float rh = TITLE_RH, pw = TITLE_PW, ph = TITLE_PH, px = TITLE_PX, py = TITLE_PY;
        anim_panel(px, py, pw, ph);
        for (int i = 0; i < 6 && open_done(); i++) {
            float ry = py + 5 + (float)i * rh;
            if (i == s_sel && s_sub == 0) ui_hilite(px + 4, ry, pw - 8, rh - 1);
            draw_icon(TITLE_ICONS[i], px + 12, ry + (rh - LH) / 2);
            gfx_text(px + 32, ry + (rh - LH) / 2, TS, WHITE, title_item(i));
        }
        if (s_sub == 1) options_draw(-40);
        break;
    }
    case SC_MENU: {
        bottom_bg(0);                 /* en pausa NO se usa CC: solo el menu principal */
        if (s_sub == 0) {
            const float rh = PAUSE_RH, pw = PAUSE_PW, ph = PAUSE_PH, px = PAUSE_PX, py = PAUSE_PY;
            anim_panel(px, py, pw, ph);
            for (int i = 0; i < 7 && open_done(); i++) {
                float ry = py + 5 + (float)i * rh;
                if (i == s_sel) ui_hilite(px + 4, ry, pw - 8, rh - 1);
                gfx_text(px + 14, ry + 2, TS, i == 4 && g_save_disabled ? RGBA(130, 130, 130, 255) : WHITE, menu_item(i));
            }
        }
        if (s_sub == 1) items_draw(2, 316);
        if (s_sub == 2) options_draw(-40);
        if (s_sub == 3) controls_draw(-40);
        break;
    }
    case SC_SAVE: case SC_LOAD:
        bottom_bg(s_prev == SC_TITLE ? 255 : 0);
        if (s_prev == SC_TITLE) gfx_rect(0, 0, 320, 240, RGBA(0, 0, 0, 150));
        saveload_draw(320);
        break;
    default:
        gfx_rect(0, 0, 320, 240, RGBA(0, 0, 0, 255));      /* mapa: negro hasta que sale un dialogo */
    }
    if (s_toast > 0) {
        float w = gfx_text_w(s_toast_s, TS) + 20;
        panel((320 - w) / 2, 200, w, LH + 8);
        gfx_text((320 - w) / 2 + 10, 204, TS, WHITE, s_toast_s);
    }
}
