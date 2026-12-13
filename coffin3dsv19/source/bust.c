// Retratos (busts) hechos como el plugin del juego Irina_VisualNovelBusts (v1.6.2, con los ajustes de su plugins.js).
// Hueco 0 = retrato dentro de la ventana de mensaje; 1..10 = retratos de pantalla.
// Se calcula todo en pixeles del juego original (1280x720) y se pasa a la 3DS solo al dibujar.
#include "tc.h"
#include <ctype.h>

#define NB 11                         /* huecos 0..10 */
#define FADE_D 8                      /* BustFadeDuration */
#define CLEAR_D 20                    /* BustClearDuration */
#define MOVE_D 20                     /* BustMoveDuration */
#define OPAC_D 20                     /* BustOpacityDuration */
#define SCALE_D 20                    /* BustScaleDuration */
#define SLIDE_DIST 144                /* BustSlideDistance */
#define SLIDE_D 20                    /* BustSlideDuration */
#define TONE_D 20                     /* BustToneDuration */
static const float DIM[4] = { -68, -68, 0, 68 };        /* BustDimValues */
static const float LIGHT[4] = { 0, 0, 0, 0 };           /* BustLightValues */
static const char *const EXPR[] = { "NORMAL", "ANGRY", "SURPRISED", "SAD" };   /* "NORMAL" + BustExpressionList */
static const float HOMEX[NB] = { 0, 2.5f, 10, 2, 9.5f, 5, 7, 2, 2, 10, 2.5f };  /* ScreenX = Graphics.boxWidth * (k / 12) */
static const int ORDER[] = { 5, 6, 4, 7, 3, 8, 2, 9, 1, 10 };                  /* orden de addChild: el 10 queda encima */

typedef struct {
    bool used;                       /* tiene (o tuvo y se esta desvaneciendo) una imagen */
    char name[64];                   /* _bustName: "" = borrado */
    char draw[64];                   /* ultima imagen cargada (sigue viendose mientras se desvanece) */
    float a, aTo; int aFr;           /* opacidad */
    float x, y;                      /* ancla (centro, pie) en pixeles del original */
    float mx0, my0, mx1, my1; int mT, mD, mTot; char mType[16];
    float sx, sy, sxTo, syTo; int sxFr, syFr;
    float tone[4], toneTo[4]; int toneFr;
    int ew, eh, ei;                  /* hoja de expresiones [EXPwxh] y expresion actual */
    int clearT;                      /* fotogramas hasta fullClear (-1 = no) */
    bool fromMsg;
} Bust;
static Bust S[NB];

static void home(int n, float *x, float *y) {
    if (n <= 0) { *x = 102; *y = 0; return; }       /* el 0 va relativo a la ventana (ver bust_body_draw) */
    *x = roundf(1280.0f * HOMEX[n] / 12.0f); *y = 720;
}
static void reset_all(int n) {      /* initSettings + resetSettings + opacity 0 */
    Bust *b = &S[n];
    memset(b, 0, sizeof *b);
    home(n, &b->x, &b->y);
    b->sx = b->sy = b->sxTo = b->syTo = 1;
    b->aTo = 255; b->clearT = -1;
    snprintf(b->mType, sizeof b->mType, "LINEAR");
    b->ew = b->eh = 1;
}
static void opacity_to(Bust *b, float t, int d) {
    b->aTo = t < 0 ? 0 : t > 255 ? 255 : t; b->aFr = d;
    if (d <= 0) b->a = b->aTo;
}
static void parse_exp(Bust *b) {
    b->ew = b->eh = 1; b->ei = 0;
    const char *e = strstr(b->name, "[EXP");
    if (!e) e = strstr(b->name, "[exp");
    if (e) { int w = 0, h = 0; if (sscanf(e + 4, "%dx%d", &w, &h) == 2 || sscanf(e + 4, "%dX%d", &w, &h) == 2) { if (w > 0) b->ew = w; if (h > 0) b->eh = h; } }
}

/* ------------------------------------------------------------ API basica */
void busts_reset(void) { for (int i = 0; i < NB; i++) reset_all(i); }
static bool s_init;
static void init(void) { if (!s_init) { s_init = true; busts_reset(); } }

void bust_load(int n, const char *name) {        /* loadBitmap("face", name) */
    init();
    if (n < 0 || n >= NB) return;
    Bust *b = &S[n];
    if (!name) name = "";
    if (strcmp(b->name, name) != 0) {
        snprintf(b->name, sizeof b->name, "%s", name);
        if (name[0]) { parse_exp(b); snprintf(b->draw, sizeof b->draw, "%s", name); b->used = true; b->clearT = -1; }
    }
    Tex *t = name[0] ? tex_get("faces", name) : NULL;
    if (name[0]) opacity_to(b, 255, FADE_D); else opacity_to(b, 0, FADE_D);
    if (g_devlog && name[0]) devlog("RETRATO %d: carga \"%s\" en (%.0f,%.0f) escala %.2fx%.2f espejo %d expresion %d/%dx%d %s", n, name, b->x, b->y,
                                    b->sx, b->sy, b->sx < 0, b->ei, b->ew, b->eh, t ? "" : "[NO SE ENCUENTRA LA IMAGEN]");
}
void bust_clear(int n, int frames) {              /* clear(d): desvanece y a los d fotogramas lo reinicia */
    init();
    if (n < 0 || n >= NB) return;
    Bust *b = &S[n];
    if (g_devlog && b->name[0]) devlog("RETRATO %d: se borra \"%s\" (%d fotogramas)", n, b->name, frames);
    bust_load(n, "");
    b->clearT = frames > 0 ? frames : 1;
    b->fromMsg = false;
}
void bust_fade(int n, bool in, int frames) { init(); if (n >= 0 && n < NB) opacity_to(&S[n], in ? 255 : 0, frames); }
void bust_mirror(int n) { init(); if (n >= 0 && n < NB) { S[n].sx = -S[n].sx; S[n].sxTo = -S[n].sxTo; } }
void busts_event_end(void) {                      /* BustAutoClear: $bust(0..10).clear() */
    init();
    if (g_devlog) devlog("RETRATOS: fin de evento -> se borran todos (BustAutoClear)");
    for (int i = 0; i < NB; i++) if (S[i].name[0]) bust_clear(i, CLEAR_D);
}
void bust_from_msg(int n) { if (n >= 0 && n < NB) S[n].fromMsg = true; }
void busts_idle_clear(void) { for (int i = 1; i < NB; i++) if (S[i].fromMsg && S[i].name[0]) bust_clear(i, CLEAR_D); }

/* ------------------------------------------------------------ acciones (texto y scripts) */
static void move_to(int n, float x, float y, int d, bool force) {
    Bust *b = &S[n];
    if (n <= 0 && !force) return;                 /* el retrato de la ventana no se mueve */
    b->mx0 = b->x; b->my0 = b->y; b->mx1 = x; b->my1 = y; b->mT = 0;
    b->mD = d > 0 ? d : 0; b->mTot = d > 1 ? d : 1;
    if (b->mD <= 0) { b->x = x; b->y = y; }
}
static void move_home(int n, int d, bool force) { float x, y; home(n, &x, &y); if (n == 0) { x = S[0].x; y = S[0].y; } move_to(n, x, y, d, force); }
static void scale_x(Bust *b, float t, int d) { t = fabsf(t); if (b->sx < 0) t = -t; b->sxTo = t; b->sxFr = d; if (d <= 0) b->sx = t; }
static void scale_y(Bust *b, float t, int d) { t = fabsf(t); if (b->sy < 0) t = -t; b->syTo = t; b->syFr = d; if (d <= 0) b->sy = t; }
static void set_tone(Bust *b, const float *t, int d) {
    for (int k = 0; k < 4; k++) { float v = t[k]; float lo = k == 3 ? 0 : -255; if (v < lo) v = lo; if (v > 255) v = 255; b->toneTo[k] = v; }
    b->toneFr = d;
    if (d <= 0) memcpy(b->tone, b->toneTo, sizeof b->tone);
}
static void set_expr(Bust *b, const char *s) {
    char u[24]; int l = 0;
    while (*s == ' ') s++;
    for (; *s && l < 23; s++) u[l++] = (char)toupper((unsigned char)*s);
    while (l > 0 && u[l - 1] == ' ') l--;
    u[l] = 0;
    for (int i = 0; i < (int)(sizeof EXPR / sizeof EXPR[0]); i++) if (!strcmp(u, EXPR[i])) { b->ei = i; return; }
    b->ei = atoi(u);
}
static void slide_in(int n, int dir, int d) {      /* dir -1 desde la izquierda, +1 desde la derecha */
    move_home(n, 0, true);
    move_to(n, S[n].x + (float)(dir * SLIDE_DIST), S[n].y, 0, true);
    move_home(n, d, true);
    opacity_to(&S[n], 255, d);
}
static void slide_out(int n, int dir, int d) { move_to(n, S[n].x + (float)(dir * SLIDE_DIST), S[n].y, d, true); opacity_to(&S[n], 0, d); }

/* nombre de la accion SIN el prefijo bust/bustMsg (MOVETO, DIM...), en mayusculas; argumentos ya separados */
static bool action(const char *act, int n, const char *const *av, int ac) {
    init();
    if (n < 0 || n >= NB) return true;
    Bust *b = &S[n];
    #define AI(i, def) ((i) < ac && av[i][0] ? atoi(av[i]) : (def))
    #define AF(i, def) ((i) < ac && av[i][0] ? (float)atof(av[i]) : (def))
    #define IS(x) (!strcmp(act, x))
    if (IS("CLEAR")) bust_clear(n, AI(1, CLEAR_D));
    else if (IS("MOVETO")) move_to(n, AF(1, 0), AF(2, 0), AI(3, MOVE_D), false);
    else if (IS("MOVEBY")) move_to(n, b->x + AF(1, 0), b->y + AF(2, 0), AI(3, MOVE_D), false);
    else if (IS("MOVETYPE")) { if (ac > 1) { char t[16]; int l = 0; for (const char *s = av[1]; *s && l < 15; s++) if (*s != ' ') t[l++] = (char)toupper((unsigned char)*s); t[l] = 0; snprintf(b->mType, sizeof b->mType, "%s", t); } }
    else if (IS("MOVEHOME")) move_home(n, AI(1, MOVE_D), false);
    else if (IS("FADEIN")) opacity_to(b, 255, AI(1, FADE_D));
    else if (IS("FADEOUT")) opacity_to(b, 0, AI(1, FADE_D));
    else if (IS("OPACITYTO")) opacity_to(b, AF(1, 255), ac > 2 ? AI(1, 0) : OPAC_D);          /* el plugin lee la duracion del 2o valor (fallo suyo) */
    else if (IS("OPACITYBY")) opacity_to(b, b->a + AF(1, 0), ac > 2 ? AI(1, 0) : OPAC_D);
    else if (IS("MIRROR")) { if (b->sx > 0) b->sx = -b->sx; b->sxTo = -fabsf(b->sxTo); }
    else if (IS("UNMIRROR")) { b->sx = fabsf(b->sx); b->sxTo = fabsf(b->sxTo); }
    else if (IS("MIRRORTOGGLE") || IS("UNMIRRORTOGGLE")) { b->sx = -b->sx; b->sxTo = -b->sxTo; }
    else if (IS("SLIDEIN")) slide_in(n, n > 5 ? 1 : -1, AI(1, SLIDE_D));
    else if (IS("SLIDEINFROMLEFT")) slide_in(n, -1, AI(1, SLIDE_D));
    else if (IS("SLIDEINFROMRIGHT")) slide_in(n, 1, AI(1, SLIDE_D));
    else if (IS("SLIDEOUT")) slide_out(n, n > 5 ? 1 : -1, AI(1, SLIDE_D));
    else if (IS("SLIDEOUTTOLEFT")) slide_out(n, -1, AI(1, SLIDE_D));
    else if (IS("SLIDEOUTTORIGHT")) slide_out(n, 1, AI(1, SLIDE_D));
    else if (IS("SCALETO")) { float s = AF(1, 1); int d = AI(2, SCALE_D); scale_x(b, s, d); scale_y(b, s, d); }
    else if (IS("SCALEBY")) { float s = AF(1, 0); int d = AI(2, SCALE_D); scale_x(b, fmaxf(0, fabsf(b->sx) + s), d); scale_y(b, fmaxf(0, fabsf(b->sy) + s), d); }
    else if (IS("SCALETOX")) scale_x(b, AF(1, 1), AI(2, SCALE_D));
    else if (IS("SCALEBYX")) scale_x(b, fmaxf(0, fabsf(b->sx) + AF(1, 0)), AI(2, SCALE_D));
    else if (IS("SCALETOY")) scale_y(b, AF(1, 1), AI(2, SCALE_D));
    else if (IS("SCALEBYY")) scale_y(b, fmaxf(0, fabsf(b->sy) + AF(1, 0)), AI(2, SCALE_D));
    else if (IS("TONE")) { float t[4] = { AF(1, 0), AF(2, 0), AF(3, 0), AF(4, 0) }; set_tone(b, t, AI(5, TONE_D)); }
    else if (IS("DIM")) set_tone(b, DIM, AI(1, TONE_D));
    else if (IS("LIGHT")) set_tone(b, LIGHT, AI(1, TONE_D));
    else if (IS("INDEX") || IS("EXP") || IS("EXPRESSION")) { if (ac > 1) set_expr(b, av[1]); }
    else if (IS("ANI") || IS("ANIMATION") || IS("REPANI") || IS("REPEATANI") || IS("REPEATINGANI") || IS("REPANIMATION") ||
             IS("REPEATANIMATION") || IS("REPEATINGANIMATION") || IS("STOPANI") || IS("CLEARANI") || IS("STOPANIMATION") || IS("CLEARANIMATION")) {
        if (g_devlog) devlog("RETRATO %d: animacion sobre el retrato (%s) no implementada", n, act);
    }
    else return false;
    if (g_devlog) devlog("RETRATO %d: %s%s%s", n, act, ac > 1 ? " " : "", ac > 1 ? av[1] : "");
    return true;
    #undef AI
    #undef AF
    #undef IS
}

/* Codigo de texto: 'code' es lo que va tras la barra (p. ej. "bustDim" o "bustMsgMoveTo"), 'args' lo de dentro de [ ]. */
bool bust_text_code(const char *code, const char *args) {
    if (strncasecmp(code, "bust", 4) != 0) return false;
    const char *act = code + 4;
    if (!strncasecmp(act, "msg", 3)) act += 3;
    char up[32]; int l = 0;
    for (; *act && l < 31; act++) up[l++] = (char)toupper((unsigned char)*act);
    up[l] = 0;
    if (!up[0]) return false;                      /* \bust[n] lo trata ui.c */
    char buf[128]; snprintf(buf, sizeof buf, "%s", args ? args : "");
    const char *av[8]; int ac = 0;
    for (char *p = buf; ac < 8;) {
        av[ac++] = p;
        char *c = strchr(p, ',');
        if (!c) break;
        *c = 0; p = c + 1;
    }
    for (int i = 0; i < ac; i++) { while (*av[i] == ' ') av[i]++; }
    return action(up, ac > 0 ? atoi(av[0]) : 0, av, ac);
}

/* $bust(n).metodo(...) desde scripts */
bool bust_script(int n, const char *m, const double *a, const char *const *as, int na) {
    init();
    if (n < 0 || n >= NB) return true;
    Bust *b = &S[n];
    char nb[8][24]; const char *av[8]; int ac = 1;
    snprintf(nb[0], sizeof nb[0], "%d", n); av[0] = nb[0];
    for (int i = 0; i < na && ac < 8; i++) {
        if (as && as[i]) av[ac++] = as[i];
        else { snprintf(nb[ac], sizeof nb[ac], "%g", a[i]); av[ac] = nb[ac]; ac++; }
    }
    if (!strcmp(m, "loadBitmap")) { const char *nm = na > 1 && as && as[1] ? as[1] : ""; bust_load(n, nm); return true; }
    if (!strcmp(m, "clear")) { bust_clear(n, na > 0 ? (int)a[0] : CLEAR_D); return true; }
    if (!strcmp(m, "fullClear")) { if (!b->name[0]) reset_all(n); return true; }
    if (!strcmp(m, "setTone")) { float t[4] = { na > 0 ? (float)a[0] : 0, na > 1 ? (float)a[1] : 0, na > 2 ? (float)a[2] : 0, na > 3 ? (float)a[3] : 0 }; set_tone(b, t, na > 4 ? (int)a[4] : TONE_D); return true; }
    if (!strcmp(m, "setExpression")) { if (na > 0) { if (as && as[0]) set_expr(b, as[0]); else b->ei = (int)a[0]; } return true; }
    if (!strcmp(m, "opacityTo")) { opacity_to(b, na > 0 ? (float)a[0] : 255, na > 1 ? (int)a[1] : OPAC_D); return true; }
    if (!strcmp(m, "opacityBy")) { opacity_to(b, b->a + (na > 0 ? (float)a[0] : 0), na > 1 ? (int)a[1] : OPAC_D); return true; }
    if (!strcmp(m, "moveTo")) { move_to(n, na > 0 ? (float)a[0] : 0, na > 1 ? (float)a[1] : 0, na > 2 ? (int)a[2] : MOVE_D, na > 3 && a[3] != 0); return true; }
    if (!strcmp(m, "moveBy")) { move_to(n, b->x + (na > 0 ? (float)a[0] : 0), b->y + (na > 1 ? (float)a[1] : 0), na > 2 ? (int)a[2] : MOVE_D, na > 3 && a[3] != 0); return true; }
    if (!strcmp(m, "moveHome")) { move_home(n, na > 0 ? (int)a[0] : MOVE_D, na > 1 && a[1] != 0); return true; }
    if (!strcmp(m, "isActionPlaying")) return true;
    /* el resto con el mismo nombre que el codigo de texto: dim, light, fadeIn, slideIn, scaleTo, mirror, unmirror... */
    char up[32]; int l = 0;
    for (const char *p = m; *p && l < 31; p++) up[l++] = (char)toupper((unsigned char)*p);
    up[l] = 0;
    /* en scripts los argumentos no llevan el numero de hueco delante: av ya lo tiene en [0] */
    return action(up, n, av, ac);
}

/* ------------------------------------------------------------ actualizar */
static float ease(float t, const char *ty) {
    const float s = 1.70158f, PI = 3.14159265f;
    if (!strcmp(ty, "INSINE")) return -cosf(t * PI / 2) + 1;
    if (!strcmp(ty, "OUTSINE")) return sinf(t * PI / 2);
    if (!strcmp(ty, "INOUTSINE")) return -0.5f * (cosf(PI * t) - 1);
    if (!strcmp(ty, "INQUAD")) return t * t;
    if (!strcmp(ty, "OUTQUAD")) return t * (2 - t);
    if (!strcmp(ty, "INOUTQUAD")) return t < 0.5f ? 2 * t * t : -1 + (4 - 2 * t) * t;
    if (!strcmp(ty, "INCUBIC")) return t * t * t;
    if (!strcmp(ty, "OUTCUBIC")) { float r = t - 1; return r * r * r + 1; }
    if (!strcmp(ty, "INOUTCUBIC")) return t < 0.5f ? 4 * t * t * t : (t - 1) * (2 * t - 2) * (2 * t - 2) + 1;
    if (!strcmp(ty, "INQUART")) return t * t * t * t;
    if (!strcmp(ty, "OUTQUART")) { float r = t - 1; return 1 - r * r * r * r; }
    if (!strcmp(ty, "INOUTQUART")) { float r = t - 1; return t < 0.5f ? 8 * t * t * t * t : 1 - 8 * r * r * r * r; }
    if (!strcmp(ty, "INQUINT")) return t * t * t * t * t;
    if (!strcmp(ty, "OUTQUINT")) { float r = t - 1; return 1 + r * r * r * r * r; }
    if (!strcmp(ty, "INOUTQUINT")) { float r = t - 1; return t < 0.5f ? 16 * t * t * t * t * t : 1 + 16 * r * r * r * r * r; }
    if (!strcmp(ty, "INEXPO")) return t == 0 ? 0 : powf(2, 10 * (t - 1));
    if (!strcmp(ty, "OUTEXPO")) return t == 1 ? 1 : -powf(2, -10 * t) + 1;
    if (!strcmp(ty, "INCIRC")) return -(sqrtf(1 - t * t) - 1);
    if (!strcmp(ty, "OUTCIRC")) { float r = t - 1; return sqrtf(1 - r * r); }
    if (!strcmp(ty, "INBACK")) return t * t * ((s + 1) * t - s);
    if (!strcmp(ty, "OUTBACK")) { float i = t - 1; return i * i * ((s + 1) * i + s) + 1; }
    if (!strcmp(ty, "OUTBOUNCE") || !strcmp(ty, "INBOUNCE")) {
        float i = !strcmp(ty, "INBOUNCE") ? 1 - t : t, r;
        if (i < 1 / 2.75f) r = 7.5625f * i * i;
        else if (i < 2 / 2.75f) { float o = i - 1.5f / 2.75f; r = 7.5625f * o * o + 0.75f; }
        else if (i < 2.5f / 2.75f) { float o = i - 2.25f / 2.75f; r = 7.5625f * o * o + 0.9375f; }
        else { float o = i - 2.625f / 2.75f; r = 7.5625f * o * o + 0.984375f; }
        return !strcmp(ty, "INBOUNCE") ? 1 - r : r;
    }
    return t;      /* LINEAR (el de plugins.js) y los demas */
}
void busts_update(void) {
    init();
    for (int i = 0; i < NB; i++) {
        Bust *b = &S[i];
        if (b->mD > 0) {
            b->mT++;
            float t = ease((float)b->mT / (float)b->mTot, b->mType);
            b->x = b->mx0 + t * (b->mx1 - b->mx0); b->y = b->my0 + t * (b->my1 - b->my0);
            if (--b->mD <= 0) { b->x = b->mx1; b->y = b->my1; }
        }
        if (b->aFr > 0) { float d = (float)b->aFr; b->a = (b->a * (d - 1) + b->aTo) / d; if (--b->aFr <= 0) b->a = b->aTo; }
        if (b->sxFr > 0) { float d = (float)b->sxFr; b->sx = (b->sx * (d - 1) + b->sxTo) / d; if (--b->sxFr <= 0) b->sx = b->sxTo; }
        if (b->syFr > 0) { float d = (float)b->syFr; b->sy = (b->sy * (d - 1) + b->syTo) / d; if (--b->syFr <= 0) b->sy = b->syTo; }
        if (b->toneFr > 0) { float d = (float)b->toneFr; for (int k = 0; k < 4; k++) b->tone[k] = (b->tone[k] * (d - 1) + b->toneTo[k]) / d; b->toneFr--; }
        if (b->clearT > 0 && --b->clearT == 0) { if (!b->name[0]) { float x0 = S[0].x, y0 = S[0].y; reset_all(i); if (i == 0) { S[0].x = x0; S[0].y = y0; } } else b->clearT = -1; }
    }
}
/* isAnyBustPlayingAnAction: mientras algo se mueve / cambia de opacidad, escala o tono, el mensaje no avanza */
bool busts_busy(void) {
    init();
    for (int i = 0; i < NB; i++) { const Bust *b = &S[i]; if (b->mD > 0 || b->aFr > 0 || b->sxFr > 0 || b->syFr > 0 || b->toneFr > 0) return true; }
    return false;
}

/* ------------------------------------------------------------ dibujar */
uint32_t tone_tint_rgba(const float *t);    /* ui.c */
static void draw_one(const Bust *b, float cx, float bottom) {
    if (!b->used || b->a < 0.5f || !b->draw[0]) return;
    Tex *t = tex_get("faces", b->draw);
    if (!t) return;
    float tw = (float)tex_w(t), th = (float)tex_h(t);
    float fw = tw / (float)(b->ew > 0 ? b->ew : 1), fh = th / (float)(b->eh > 0 ? b->eh : 1);
    int ei = b->ei < 0 ? 0 : b->ei;
    float fx = (float)(ei % (b->ew > 0 ? b->ew : 1)) * fw, fy = (float)(ei / (b->ew > 0 ? b->ew : 1)) * fh;
    if (fy + fh > th + 0.5f) { fx = 0; fy = 0; }
    float w = fw * fabsf(b->sx), h = fh * fabsf(b->sy);
    if (w < 0.5f || h < 0.5f) return;
    tex_draw_xf(t, cx, bottom, w / 2, h, w, h, fx, fy, fw, fh, 0, (int)(b->a + 0.5f), b->sx < 0, tone_tint_rgba(b->tone));
}
/* huecos 1..10, en el orden del plugin; debajo de las imagenes del juego */
void busts_draw(void) {
    init();
    for (size_t k = 0; k < sizeof ORDER / sizeof ORDER[0]; k++) {
        const Bust *b = &S[ORDER[k]];
        draw_one(b, b->x * OSC, SCR_H - (720.0f - b->y) * OSC);
    }
}
/* hueco 0: dentro de la ventana de mensaje (ScreenX = 102 px desde su borde izquierdo, pie en el borde de abajo) */
bool bust_body_active(void) { init(); return S[0].used && S[0].a >= 0.5f; }
void bust_body_draw(float wx, float wbottom) { init(); draw_one(&S[0], wx + S[0].x * OSC, wbottom + S[0].y * OSC); }
float bust_center_x(int n) { init(); return (n >= 0 && n < NB) ? S[n].x * OSC : 0; }
