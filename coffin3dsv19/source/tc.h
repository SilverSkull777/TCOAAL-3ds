// TCOAAL 3DS port - cabecera comun
#ifndef TC_H
#define TC_H
#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <math.h>

#define PORT_VERSION "v43"

#ifndef ROOT
#define ROOT "sdmc:/3ds/coffin/"
#endif

#define TILE 15            /* 48 px originales * 0.3125 */
#define SCR_W 400
#define SCR_H 240
#define MAX_EV 200
#define MAX_PIC 24
#define MAX_BUST 12
#define MAX_SW 2048
#define MAX_VAR 2048
#define MAX_ITEMS 512
#define OSC 0.3125f        /* pixeles del juego original (1280x720) -> pixeles de la 3DS */

/* ------------------------------------------------------------ comun */
void logf_(const char *fmt, ...);
extern bool g_devlog;                              /* opcion "Dev log" de Ajustes: devlog.txt con todo detalle */
void devlog(const char *fmt, ...) __attribute__((format(printf, 1, 2)));
void devlog_set(bool on);
void devlog_flush(void);
char *read_file(const char *path, size_t *len);   /* termina en NUL; free() */

/* botones logicos */
enum { BTN_OK = 1, BTN_CANCEL = 2, BTN_UP = 4, BTN_DOWN = 8, BTN_LEFT = 16, BTN_RIGHT = 32,
       BTN_DASH = 64, BTN_FAST = 128, BTN_MENU = 256 };
extern uint32_t in_down, in_held;
extern bool g_tdown;        /* la pantalla tactil se acaba de tocar este fotograma */
extern int g_tx, g_ty;      /* posicion del toque (pantalla de abajo, 320x240) */

/* ------------------------------------------------------------ json */
typedef enum { J_NULL = 0, J_FALSE, J_TRUE, J_NUM, J_STR, J_ARR, J_OBJ } JType;
typedef struct JV JV;
struct JV {
    uint8_t t;
    uint32_t n;            /* elementos en arrays/objetos */
    const char *key;       /* clave si es hijo de un objeto */
    union { double num; const char *s; JV *items; } u;
};
typedef struct Chunk Chunk;
typedef struct { Chunk *head; } Arena;
void arena_free(Arena *a);
const JV *json_parse(Arena *a, const char *s, size_t len);   /* s[len] debe ser NUL */
const JV *jget(const JV *o, const char *key);
const JV *jat(const JV *a, int i);
int jlen(const JV *v);
int jint(const JV *v, int def);
double jnum(const JV *v, double def);
const char *jstr(const JV *v, const char *def);
bool jbool(const JV *v, bool def);

/* ------------------------------------------------------------ textos */
bool text_load(const char *path);
bool text_lines(const char *id, char *dst, int cap);   /* une las lineas con '\n' */
const char *text_label(const char *id);                /* NULL si no existe */
const char *tr(const char *en);                         /* texto de la interfaz en el idioma del juego ("A|B" = alternativas) */
void log_flush(void);                                   /* escribe ya lo acumulado en log.txt */
void log_set_buffered(bool on);                         /* true: el log se acumula en memoria (sin tirones en la SD) */
int ui_pic_count(void);                                 /* imagenes visibles ahora (diagnostico) */
void audio_preload_used(void (*tick)(float), float p0, float p1);   /* precarga los SE mas usados segun se_used.txt */
void ui_log_flush(void);                                /* escribe en log.txt las anotaciones de tr() guardadas en memoria */
void audio_preload_se(const char *name);                /* carga un SE en la cache y lo deja fijo (sonidos del menu) */
void scene_preload(void (*tick)(float));
void scene_draw_loading(void);                          /* fondo negro + imagen LOADING... (cambio de sala y carga inicial) */                               /* carga y fija texturas y sonidos del menu para que abrirlo no de tirones */
const char *text_language(void);                        /* nombre del idioma del texto convertido ("Español", "English"...) */
const char *text_menu(const char *key);               /* NULL si no existe */

/* ------------------------------------------------------------ estado */
extern uint8_t g_sw[MAX_SW];
extern int g_var[MAX_VAR];
extern int g_items[MAX_ITEMS];
extern int g_party[8], g_party_n;
extern bool g_save_disabled, g_menu_disabled;
extern int g_refresh;
extern uint32_t g_frames;
bool ss_get(int map, int ev, int ch);       /* ch: 1..4 = A..D */
void ss_set(int map, int ev, int ch, bool v);
void state_reset(void);
bool party_has(int actor);
extern Arena g_dbArena;
extern const JV *DB_SYSTEM, *DB_ACTORS, *DB_ITEMS, *DB_COMMON;
bool db_load(void);
const char *jv_brief(const JV *v, char *buf, int cap);   /* JSON resumido para el Dev log */
extern const JV *DB_WEAPONS, *DB_ARMORS, *DB_ANIMS, *DB_TILESETS;   /* se cargan al primer uso */
const JV *db_lazy(const JV **slot, const char *file);
const char *actor_char_name(int actor);
int actor_char_index(int actor);
void actor_set_char(int actor, const char *name, int idx);
void actor_chars_reset(void);
const char *name_tr(const char *en);
const char *item_name(int id);
const char *label_loose(const char *s);               /* "(label)[ID]" / "label ID" / "ID" -> texto traducido, o NULL */

/* ------------------------------------------------------------ script */
typedef struct { int mapId, evId; } SCtx;
double script_eval(const char *expr, const SCtx *c);
void script_exec(const char *code, const SCtx *c);

/* ------------------------------------------------------------ mundo */
typedef struct Interp Interp;
typedef struct {
    const JV *list; int idx; bool repeat, skip; int waitCount; bool active; int retry; int age;
} Route;
typedef struct Chr {
    bool active, erased, isPlayer, locked, transparent;
    int id;
    int x, y; float rx, ry; int dir;
    int speed, freq;
    char name[40]; int index;
    int pattern, origPattern, animCount, stopCount;
    int prio, trigger, moveType;
    int pageIdx;
    const JV *ev, *list;
    bool through, dirFix, walkAnim, stepAnim;
    Route page, forced;       /* ruta de la pagina (custom) y ruta forzada (205) */
    int opacity;
    int balloon;
    int flashT, flashD; uint32_t flashC;   /* destello de una animacion sobre el personaje (color RGBA, fotogramas) */
    int hideT;                              /* la animacion oculta al personaje estos fotogramas */
} Chr;

typedef struct {
    int mapId, w, h; bool loaded;
    Arena arena; const JV *map;
    uint8_t *region;
    char ground[48], par[48];
    Chr pl; Chr ev[MAX_EV]; int evMax;      /* ev[i] = evento con id i */
    Interp *par_i;                           /* interpretes paralelos [MAX_EV] */
    bool pl_visible;
    struct { bool pending; int phase, map, x, y, dir, fade; } tr;
    Arena retired[4]; int nretired;
    float camx, camy; bool camfocus; float focx, focy; int camt;   /* camara en px */
    int mapW_px, mapH_px;
    bool folHide; Chr fol[3]; int nfol; struct { int x, y; } hist[4];     /* seguidores */
    float scx, scy; int scDir; float scRest, scSpd;                       /* desplazamiento del mapa (204), en px de 3DS */
    char mvpar[48];                                                       /* parallax de MV (parallaxName / comando 284) */
} World;
extern World W;

bool world_load(int mapId);
bool world_action_hint(void);   /* el jugador esta parado ante algo que se puede examinar (A): sale el ojo */
void world_refresh(void);
void world_update(bool allowInput);
Chr *chr_get(int id, const Interp *in);
bool chr_moving(const Chr *c);
void world_transfer(int map, int x, int y, int dir, int fade);
void world_set_start(int map, int x, int y, int dir);
void world_free(void);
bool start_pending(void);
void cam_focus(float tx, float ty, int frames);   /* en casillas; frames<0 = volver al jugador */
extern int g_start_req;                            /* evento a iniciar (script) */
void chr_start_move(Chr *c, const JV *route);      /* ruta forzada (205) */
bool chr_move_straight(Chr *c, int d);             /* un paso (scripts) */
void chr_turn_player(Chr *c, bool away);           /* mirar hacia / de espaldas al jugador (scripts) */
void map_scroll(int dir, int dist, int speed);     /* comando 204 */
bool map_scrolling(void);
void map_set_display(float tx, float ty);          /* $gameMap.setDisplayPos (casillas) */
void fol_gather(void);                             /* comando 217 */
bool fol_gathered(void);
int map_tile_id(int x, int y, int layer);          /* capa 0..3 */
int map_terrain_tag(int x, int y);
extern int g_ce_req;                               /* evento comun pedido por un script ($gameTemp.reserveCommonEvent) */

/* ------------------------------------------------------------ interprete */
typedef enum { WM_NONE = 0, WM_FRAMES, WM_MSG, WM_CHOICE, WM_ROUTE, WM_FADE, WM_PIC, WM_TRANSFER, WM_BALLOON, WM_SCROLL, WM_ANIM, WM_GATHER, WM_ITEM } WaitMode;
typedef struct { const JV *list; int pc; int8_t br[32]; } Frame;
struct Interp {
    bool running, parallel;
    int evId, mapId;
    Frame fr[6]; int depth;
    int wait, mode, arg, numVar;
    int itemVar; int16_t selIds[8];     /* comando 104: variable y objetos que se ofrecen */
};
extern Interp g_main;
void interp_setup(Interp *in, const JV *list, int mapId, int evId, bool parallel);
void interp_update(Interp *in);
void interp_stop(Interp *in);
extern int g_unknown_cmds[512];
void resolve_text(const char *in, char *out, int cap);   /* (lines)[ID] (label)[ID] (menu)[K] */

/* ------------------------------------------------------------ ui */
void msg_show(const char *face, int faceIdx, int bg, int pos, const char *raw);
bool msg_busy(void);
void choice_show(const char **items, int n, int cancel, int def);
bool choice_busy(void);
void numinput_show(int digits, int initial);      /* comando 103: entrada de numeros */
int choice_result(void);
void msg_update(void);

void bust_load(int n, const char *name);
void bust_clear(int n, int frames);
void bust_fade(int n, bool in, int frames);
void bust_mirror(int n);
void busts_event_end(void);          /* BustAutoClear: fin de un evento de mapa no paralelo */
/* bust.c (Irina_VisualNovelBusts) */
void busts_reset(void);
void busts_update(void);
bool busts_busy(void);
void busts_draw(void);
void busts_idle_clear(void);
void bust_from_msg(int n);
bool bust_text_code(const char *code, const char *args);
bool bust_script(int n, const char *method, const double *a, const char *const *as, int na);
bool bust_body_active(void);
void bust_body_draw(float wx, float wbottom);

void pic_show(int id, const char *name, int origin, float x, float y, float sx, float sy, int opacity, int blend);
void pic_move(int id, int origin, float x, float y, float sx, float sy, int opacity, int blend, int dur);
void pic_erase(int id);
void pic_rotate(int id, int speed);                                  /* comando 233 */
void pic_tint(int id, int r, int g, int b, int gray, int dur);       /* comando 234 */
int pic_wait_left(void);
void pics_clear(void);

void fx_fade(int target, int frames);
void fx_tone(int r, int g, int b, int gray, int frames);
void fx_shake(int power, int speed, int frames);
bool fx_busy(void);
void fx_reset(void);
bool ui_blackout(void);     /* pantalla totalmente tapada (fundido, tono o imagen opaca) */
void ui_unblack(void);      /* destapa la pantalla (red de seguridad) */
void ui_update(void);
extern int fx_alpha;
float fx_shake_x(void);
void ui_draw_pre(void);     /* tono, imagenes, fundido */
void ui_draw_post(void);
bool ui_msg_waiting(void);  /* hay un mensaje en pantalla y no hay opciones */
void ui_draw_bottom(void);  /* pantalla de abajo con los cuadros de dialogo */
extern int g_bottom_mode;    /* retratos, mensajes, opciones */
void ui_panel(float x, float y, float w, float h);      /* panel azul oscuro del juego */
void ui_hilite(float x, float y, float w, float h);     /* fila seleccionada (verde azulado) */
void ui_se(int idx);        /* sonido de sistema: 0 cursor 1 ok 2 cancel 3 error */
#define SYS_WINDOW  "ffacabd73f8529e9"   /* Window.png: skin, cursor, chevron */
#define SYS_MSGBOX  "65a05ab7b4f18191"   /* caja de dialogo */
#define SYS_BALLOON "f8410e597b074776"   /* globos del juego: 8 cuadros x 15 filas (la 15 es el ojo de "examinar") */
#define BALLOON_ROWS 15
#define SYS_LOADING "e5230bf37c4fabb0"
#define SYS_CHOICE  "7264681f0ab11b47"   /* tiras de papel de las opciones (clara = elegida, oscura = resto) */
#define ICO_STAR    "73b473e346224cb1"
#define ICO_PLAY    "8b8bdf10b5c3bc7b"
#define ICO_GEAR    "7c493e2658ac87cb"
#define ICO_CHAT    "f633ab2ca861decf"
#define ICO_BOOK    "42f813e66a22d1ca"
#define ICO_BOOK2   "5c380e0964eed8e4"
#define ICO_EYE     "547ae1cf2d9eecf9"
#define ICO_POWER   "f9248bf25001c910"
void ui_icon(const char *hash, float x, float y);   /* icono 26x26 original (8x8 px en pantalla) */
#define TS 0.42f             /* escala del texto */
#define LH 14                /* alto de linea */
#define VY 7                 /* margen vertical de la vista 400x225 */

/* ------------------------------------------------------------ gfx */
typedef struct Tex Tex;
Tex *tex_get(const char *cat, const char *name);
int tex_w(const Tex *t);
int tex_h(const Tex *t);
void tex_draw(Tex *t, float x, float y, int alpha, bool flipx);
void tex_draw_sub(Tex *t, float x, float y, int fx, int fy, int fw, int fh, int alpha, bool flipx);
void tex_flush_unused(void);
void tex_pin(Tex *t);
void tex_blit(Tex *t, float dx, float dy, float dw, float dh, float sx, float sy, float sw, float sh, int alpha, uint32_t tint);
void gfx_font_init(void);
void gfx_blend(int mode);   /* 0 normal, 1 aditivo, 2 multiplicar, 3 pantalla */
void tex_draw_ex(Tex *t, float x, float y, float w, float h, int alpha, bool flipx);
/* con giro: (px,py) punto de giro en pantalla, (ax,ay) ese punto dentro del rectangulo dibujado, angulo en radianes;
   fuente en medidas logicas de la textura; tint RGBA (0 = sin tinte, alfa = cuanto) */
void tex_draw_xf(Tex *t, float px, float py, float ax, float ay, float w, float h, float fx, float fy, float fw, float fh,
                 float angle, int alpha, bool flipx, uint32_t tint);
void gfx_init(void);
void gfx_exit(void);
void gfx_frame_begin(void);
void gfx_frame_end(void);
void gfx_target(int bottom);
void gfx_stereo(float slider);        /* 0 = 2D; >0 = intensidad del control 3D */
bool gfx_stereo_on(void);
void gfx_target_eye(int eye);         /* pantalla de arriba, ojo 0 = izquierdo, 1 = derecho */
void gfx_depth(float d);              /* profundidad de lo que se dibuja a continuacion: >0 sale de la pantalla, <0 se aleja */
float gfx_gpu_ms(void);
float gfx_cpu_ms(void);
int gfx_tex_count(void);
void gfx_rect(float x, float y, float w, float h, uint32_t rgba);
float gfx_text_w(const char *s, float scale);
void *gfx_text_make(const char *s);                 /* en el buffer de mensajes */
void gfx_text_draw(void *h, float x, float y, float scale, uint32_t rgba);
void gfx_msgbuf_reset(void);
void gfx_text(float x, float y, float scale, uint32_t rgba, const char *s);   /* inmediato */
#define RGBA(r, g, b, a) ((uint32_t)(r) | ((uint32_t)(g) << 8) | ((uint32_t)(b) << 16) | ((uint32_t)(a) << 24))

/* ------------------------------------------------------------ audio */
enum { AK_BGM = 0, AK_BGS = 1, AK_ME = 2, AK_SE = 3 };
void audio_init(void);
void audio_exit(void);
void audio_play(int kind, const char *name, int vol, int pitch, int pan);
void audio_stop(int kind);
void audio_fadeout(int kind, int secs);
bool audio_me_playing(void);
bool audio_ok(void);
void audio_update(void);
void audio_set_volume(int music, int se);   /* 0..100 */
extern int g_vol_music, g_vol_se;     /* fundidos y fin de ME; una vez por frame */
typedef struct { char name[64]; int vol, pitch, pan; int64_t pos; } AudioMem;
bool audio_current(int kind, AudioMem *m);        /* que suena ahora (BGM/BGS) y por donde va */
void audio_play_at(int kind, const AudioMem *m);  /* vuelve a poner una pista desde una posicion (Resume BGM) */

/* ------------------------------------------------------------ extra.c: sistemas añadidos en la v36 */
extern int g_gold, g_steps, g_savecount;
extern int g_weapons[MAX_ITEMS], g_armors[MAX_ITEMS];
extern char g_inv_char[24];                     /* plugin inv_<nombre>: de quien es el inventario que se muestra */
void extra_reset(void);                         /* partida nueva / volver al titulo */
void extra_update(void);                        /* una vez por fotograma (temporizador, clima, destellos, animaciones) */
void timer_start(int frames);
void timer_stop(void);
bool timer_on(void);
int timer_seconds(void);
void fx_flash(int r, int g, int b, int a, int frames);      /* comando 224 */
void weather_set(int type, int power, int frames);          /* comando 236: 0 nada, 1 lluvia, 2 tormenta, 3 nieve */
void anim_start(Chr *target, int animId);                   /* comando 212 */
bool anim_playing(const Chr *target);
void anim_draw(float ox, float oy);                         /* en coordenadas del mapa (despues de los personajes) */
void extra_draw_lower(void);                                /* clima (debajo de las imagenes) */
void extra_draw_upper(void);                                /* temporizador y destello (encima de las imagenes) */
void bgm_save(void);                                        /* comando 243 */
void bgm_resume(void);                                      /* comando 244 */
const char *actor_name(int actor);                          /* con el cambio de nombre (320) */
void actor_set_name(int actor, const char *name);
void actor_set_nick(int actor, const char *name);
void extra_save(FILE *f);                                   /* bloque opcional al final de la partida */
bool extra_load_block(FILE *f, const char tag[4]);         /* true si el bloque era suyo */
bool gtag_has(const char *name);                             /* plugin "global tag <nombre>" / script globalTag() */
void gtag_set(const char *name);
void extra_after_load(void);                                /* musica guardada, etc. */
/* OrangeOverlay (plugins.js): interruptores 1 niebla, 2 luz, 3 parallax "par", 4 sombra; "Quick Start" los enciende al empezar */
#define OVL_SW_PAR 3
extern int g_par_op;                                        /* opacidad de la capa "par" (sube/baja 10 por fotograma) */
void overlay_quick_start(void);

/* ------------------------------------------------------------ guardado */
bool save_game(int slot);
bool load_game(int slot);
bool save_exists(int slot, int *map, uint32_t *playframes);
bool save_peek(int slot, int *map, uint32_t *playframes, int *pn, int *party);
extern uint32_t g_playframes;

/* ------------------------------------------------------------ escenas */
void scene_render(void);
void scene_render_bottom(void);   /* pantalla de abajo en el modo "Menus y dialogos abajo" */
enum { SC_TITLE = 0, SC_MAP, SC_MENU, SC_SAVE, SC_LOAD };
extern int g_scene;
void scene_open(int sc);
void scene_update(void);
void scene_init(void);
extern int g_opt_msgspeed;
extern bool g_quit;
#endif
