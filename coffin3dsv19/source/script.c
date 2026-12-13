// Evaluador de expresiones/scripts de MV (subconjunto) para el port
#include "tc.h"
#include <ctype.h>

int g_start_req = 0;
static const char *s_cur_src;       /* texto del script en curso (para SceneManager.push(Scene_X)) */
static struct { int vol, pitch, pan; } s_obj = { 90, 100, 0 };   /* numeros del ultimo objeto literal {name, volume...} */

typedef struct { double n; const char *s; } Val;
typedef struct { const char *p; const SCtx *c; } S;
static double expr(S *s, const char **str);
static const char *parse_strlit(S *s, char *buf, int cap);
static bool idchar(char ch);

/* variables locales de un script (var/let/const): solo numeros */
#define NARG 12          /* argumentos por llamada (showPicture/movePicture usan 9-10) */
#define NLOC 24
static struct { char k[24]; double v; } s_loc[NLOC]; static int s_nloc;
static double *loc_ref(const char *k, bool create) {
    for (int i = 0; i < s_nloc; i++) if (!strcmp(s_loc[i].k, k)) return &s_loc[i].v;
    if (!create || s_nloc >= NLOC || strlen(k) >= 24) return NULL;
    snprintf(s_loc[s_nloc].k, 24, "%s", k); s_loc[s_nloc].v = 0; return &s_loc[s_nloc++].v;
}

static void ws(S *s) { while (*s->p == ' ' || *s->p == '\t' || *s->p == '\n' || *s->p == '\r') s->p++; }

static void log_once(const char *key) {
    devlog("SCRIPT: funcion no implementada \"%s\" (devuelve 0)", key);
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
    if (IS("$gameParty.hasItem") || IS("$gameParty.numItems") || IS("$gameParty.gainItem") || IS("$gameParty.loseItem")) {
        /* $dataItems[n] -> n, $dataWeapons[n] -> 100000+n, $dataArmors[n] -> 200000+n */
        int code = n > 0 ? (int)a[0] : 0, id = code % 100000;
        int *arr = code >= 200000 ? g_armors : code >= 100000 ? g_weapons : g_items;
        if (id < 0 || id >= MAX_ITEMS) return 0;
        if (IS("$gameParty.hasItem")) return arr[id] > 0;
        if (IS("$gameParty.numItems")) return arr[id];
        int q = n > 1 ? (int)a[1] : 1; if (IS("$gameParty.loseItem")) q = -q;
        arr[id] += q; if (arr[id] < 0) arr[id] = 0; g_refresh = 1;
        return 0;
    }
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
        /* $bust(n).metodo(...) del plugin Irina_VisualNovelBusts (bust.c): loadBitmap, clear, dim, light, setTone,
           moveTo/By/Home, slideIn/Out, fadeIn/Out, opacityTo/By, scaleTo..., mirror/unmirror, setExpression */
        int b = n > 0 ? (int)a[0] : 0;
        if (!bust_script(b, k + 6, a + 1, as + 1, n > 0 ? n - 1 : 0)) log_once(k);
        return 0;
    }
    {   /* metodos de personaje: $gamePlayer.x / $gameMap.event(n).x / this.character(n).x */
        Chr *ch = NULL; const char *m = NULL; int o = 0;
        if (!strncmp(k, "$gamePlayer.", 12)) { ch = &W.pl; m = k + 12; }
        else if (!strncmp(k, "$gameMap.event.", 15) && n > 0) { int id = (int)a[0]; ch = (id > 0 && id < MAX_EV && W.ev[id].active) ? &W.ev[id] : NULL; m = k + 15; o = 1; if (!ch) return 0; }
        else if (!strncmp(k, "this.character.", 15) && n > 0) { int id = (int)a[0]; if (id == 0 && c) id = c->evId; ch = id < 0 ? &W.pl : (id > 0 && id < MAX_EV && W.ev[id].active) ? &W.ev[id] : NULL; m = k + 15; o = 1; if (!ch) return 0; }
        if (ch && m) {
            double *b = a + o; int bn = n - o; const char **bs = as + o;
            #define M(x) (!strcmp(m, x))
            if (M("x")) return ch->x;
            if (M("y")) return ch->y;
            if (M("direction")) return ch->dir;
            if (M("isMoving")) return chr_moving(ch);
            if (M("isTransparent")) return ch->transparent;
            if (M("opacity")) return ch->opacity;
            if (M("moveSpeed")) return ch->speed;
            if (M("regionId")) return (W.region && ch->x >= 0 && ch->y >= 0 && ch->x < W.w && ch->y < W.h) ? W.region[ch->y * W.w + ch->x] : 0;
            if (M("screenX")) return floor(((ch->rx * TILE + TILE / 2.0f) - W.camx) / OSC + 0.5);
            if (M("screenY")) return floor(((ch->ry * TILE + TILE - 2.0f) - W.camy - VY) / OSC + 0.5);
            if (M("setTransparent")) { ch->transparent = bn > 0 && b[0] != 0; return 0; }
            if (M("setOpacity")) { ch->opacity = bn > 0 ? (int)b[0] : 255; return 0; }
            if (M("setDirection")) { if (bn > 0 && !ch->dirFix) ch->dir = (int)b[0]; return 0; }
            if (M("locate") || M("setPosition")) { if (bn > 1) { ch->x = (int)b[0]; ch->y = (int)b[1]; ch->rx = (float)ch->x; ch->ry = (float)ch->y; } return 0; }
            if (M("jump")) { if (bn > 1) { ch->x += (int)b[0]; ch->y += (int)b[1]; } return 0; }
            if (M("erase")) { if (ch != &W.pl) { ch->erased = true; g_refresh = 1; } return 0; }
            if (M("start")) { if (ch != &W.pl) g_start_req = ch->id; return 0; }
            if (M("requestBalloon")) { if (bn > 0) ch->balloon = (int)b[0] * 1000 + 76; return 0; }
            if (M("isBalloonPlaying")) return ch->balloon > 0;
            if (M("requestAnimation")) { if (bn > 0) anim_start(ch, (int)b[0]); return 0; }
            if (M("isAnimationPlaying")) return anim_playing(ch);
            if (M("moveStraight")) { if (bn > 0) chr_move_straight(ch, (int)b[0]); return 0; }
            if (M("turnTowardPlayer")) { chr_turn_player(ch, false); return 0; }
            if (M("turnAwayFromPlayer")) { chr_turn_player(ch, true); return 0; }
            if (M("setMoveSpeed")) { if (bn > 0) ch->speed = (int)b[0]; return 0; }
            if (M("setMoveFrequency")) { if (bn > 0) ch->freq = (int)b[0]; return 0; }
            if (M("setThrough")) { ch->through = bn > 0 && b[0] != 0; return 0; }
            if (M("setWalkAnime")) { ch->walkAnim = bn > 0 && b[0] != 0; return 0; }
            if (M("setStepAnime")) { ch->stepAnim = bn > 0 && b[0] != 0; return 0; }
            if (M("setDirectionFix")) { ch->dirFix = bn > 0 && b[0] != 0; return 0; }
            if (M("setPriorityType")) { if (bn > 0) ch->prio = (int)b[0]; return 0; }
            if (M("setPattern")) { if (bn > 0) ch->pattern = (int)b[0]; return 0; }
            if (M("setImage")) { if (bn > 0 && bs[0]) { snprintf(ch->name, sizeof ch->name, "%s", bs[0]); ch->index = bn > 1 ? (int)b[1] : 0; } return 0; }
            if (M("gatherFollowers")) { fol_gather(); return 0; }
            if (M("areFollowersGathered") || M("areFollowersGathering")) return M("areFollowersGathered") ? fol_gathered() : !fol_gathered();
            #undef M
        }
    }
    /* pantalla */
    if (IS("$gameScreen.startFadeOut")) { fx_fade(255, n ? (int)a[0] : 24); return 0; }
    if (IS("$gameScreen.startFadeIn")) { fx_fade(0, n ? (int)a[0] : 24); return 0; }
    if (IS("$gameScreen.startTint")) { if (n >= 4) fx_tone((int)a[0], (int)a[1], (int)a[2], (int)a[3], n > 4 ? (int)a[4] : 0); return 0; }
    if (IS("$gameScreen.startFlash")) { if (n >= 4) fx_flash((int)a[0], (int)a[1], (int)a[2], (int)a[3], n > 4 ? (int)a[4] : 8); return 0; }
    if (IS("$gameScreen.startShake")) { if (n >= 3) fx_shake((int)a[0], (int)a[1], (int)a[2]); return 0; }
    if (IS("$gameScreen.changeWeather")) {
        int t = (n > 0 && as[0]) ? (!strcmp(as[0], "rain") ? 1 : !strcmp(as[0], "storm") ? 2 : !strcmp(as[0], "snow") ? 3 : 0) : 0;
        weather_set(t, n > 1 ? (int)a[1] : 0, n > 2 ? (int)a[2] : 0); return 0;
    }
    if (IS("$gameScreen.showPicture")) { if (n >= 9 && as[1]) pic_show((int)a[0], as[1], (int)a[2], (float)a[3], (float)a[4], (float)a[5], (float)a[6], (int)a[7], (int)a[8]); return 0; }
    if (IS("$gameScreen.movePicture")) { if (n >= 9) pic_move((int)a[0], (int)a[1], (float)a[2], (float)a[3], (float)a[4], (float)a[5], (int)a[6], (int)a[7], (int)a[8]); return 0; }
    if (IS("$gameScreen.erasePicture")) { if (n > 0) pic_erase((int)a[0]); return 0; }
    if (IS("$gameScreen.rotatePicture")) { if (n > 1) pic_rotate((int)a[0], (int)a[1]); return 0; }
    if (IS("$gameScreen.tintPicture")) { if (n >= 5) pic_tint((int)a[0], (int)a[1], (int)a[2], (int)a[3], (int)a[4], n > 5 ? (int)a[5] : 0); return 0; }
    if (IS("$gameScreen.clearPictures")) { pics_clear(); return 0; }
    /* temporizador */
    if (IS("$gameTimer.start")) { timer_start(n ? (int)a[0] : 0); return 0; }
    if (IS("$gameTimer.stop")) { timer_stop(); return 0; }
    if (IS("$gameTimer.seconds")) return timer_seconds();
    if (IS("$gameTimer.isWorking")) return timer_on();
    /* grupo, oro, objetos */
    if (IS("$dataItems")) return n ? a[0] : 0;
    if (IS("$dataWeapons")) return n ? 100000 + a[0] : 0;
    if (IS("$dataArmors")) return n ? 200000 + a[0] : 0;
    if (IS("$gameParty.gold")) return g_gold;
    if (IS("$gameParty.gainGold")) { if (n) { g_gold += (int)a[0]; if (g_gold < 0) g_gold = 0; } return 0; }
    if (IS("$gameParty.loseGold")) { if (n) { g_gold -= (int)a[0]; if (g_gold < 0) g_gold = 0; } return 0; }
    if (IS("$gameParty.steps")) return g_steps;
    if (IS("$gameParty.leader.actorId")) return g_party_n > 0 ? g_party[0] : 0;
    if (IS("$gameParty.members.actorId")) { int i = n ? (int)a[0] : 0; return (i >= 0 && i < g_party_n) ? g_party[i] : 0; }
    if (IS("$gameParty.addActor")) { if (n && !party_has((int)a[0]) && g_party_n < 8) { g_party[g_party_n++] = (int)a[0]; g_refresh = 1; } return 0; }
    if (IS("$gameParty.removeActor")) { if (n) for (int i = 0; i < g_party_n; i++) if (g_party[i] == (int)a[0]) { for (int j = i; j < g_party_n - 1; j++) g_party[j] = g_party[j + 1]; g_party_n--; g_refresh = 1; break; } return 0; }
    if (IS("$gameActors.actor.setName")) { if (n > 1 && as[1]) actor_set_name((int)a[0], as[1]); return 0; }
    if (IS("$gameActors.actor.setNickname")) { if (n > 1 && as[1]) actor_set_nick((int)a[0], as[1]); return 0; }
    if (IS("$gameActors.actor.setCharacterImage")) { if (n > 1 && as[1]) actor_set_char((int)a[0], as[1], n > 2 ? (int)a[2] : 0); return 0; }
    if (IS("$gameActors.actor.actorId")) return n ? a[0] : 0;
    /* sistema, escenas */
    if (IS("$gameSystem.saveBgm")) { bgm_save(); return 0; }
    if (IS("$gameSystem.replayBgm")) { bgm_resume(); return 0; }
    if (IS("$gameSystem.saveCount")) return g_savecount;
    if (IS("$gameSystem.playtime")) return (int)(g_playframes / 60);
    if (IS("globalTag")) { bool r = n > 0 && as[0] && gtag_has(as[0]); devlog("SCRIPT: globalTag(\"%s\") -> %d", n > 0 && as[0] ? as[0] : "", r); return r; }
    if (IS("$gameTemp.reserveCommonEvent")) { if (n) g_ce_req = (int)a[0]; return 0; }
    if (IS("SceneManager.push") || IS("SceneManager.goto")) {      /* el argumento (Scene_Menu...) llega como nombre desconocido: se mira el texto */
        const char *t = strstr(s_cur_src ? s_cur_src : "", k); t = t ? strchr(t, '(') : NULL;
        if (t && (strstr(t, "Scene_Menu") == t + 1 || strstr(t, "Scene_Item") == t + 1)) scene_open(SC_MENU);
        else if (t && strstr(t, "Scene_Save") == t + 1) scene_open(SC_SAVE);
        else if (t && strstr(t, "Scene_Load") == t + 1) scene_open(SC_LOAD);
        else if (t && (strstr(t, "Scene_Title") == t + 1 || strstr(t, "Scene_Gameover") == t + 1)) scene_open(SC_TITLE);
        return 0;
    }
    if (!strncmp(k, "Scene_", 6) || !strncmp(k, "Window_", 7)) return 0;
    /* mapa */
    if (IS("$gameMap.startScroll")) { if (n >= 3) map_scroll((int)a[0], (int)a[1], (int)a[2]); return 0; }
    if (IS("$gameMap.isScrolling")) return map_scrolling();
    if (IS("$gameMap.setDisplayPos")) { if (n >= 2) map_set_display((float)a[0], (float)a[1]); return 0; }
    if (IS("$gameMap.displayX")) return W.camx / TILE;
    if (IS("$gameMap.displayY")) return W.camy / TILE;
    if (IS("$gameMap.width")) return W.w;
    if (IS("$gameMap.height")) return W.h;
    if (IS("$gameMap.tileId")) return n >= 3 ? map_tile_id((int)a[0], (int)a[1], (int)a[2]) : 0;
    if (IS("$gameMap.terrainTag")) return n >= 2 ? map_terrain_tag((int)a[0], (int)a[1]) : 0;
    if (IS("$gameMap.changeParallax")) { if (n && as[0]) snprintf(W.mvpar, sizeof W.mvpar, "%s", as[0]); return 0; }
    if (IS("$gamePlayer.gatherFollowers")) { fol_gather(); return 0; }
    /* audio */
    if (!strncmp(k, "AudioManager.", 13)) {
        const char *m = k + 13; const char *nm = (n > 0 && as[0]) ? as[0] : "";
        if (!strcmp(m, "playSe")) audio_play(AK_SE, nm, s_obj.vol, s_obj.pitch, s_obj.pan);
        else if (!strcmp(m, "playBgm")) { if (nm[0]) audio_play(AK_BGM, nm, s_obj.vol, s_obj.pitch, s_obj.pan); else audio_stop(AK_BGM); }
        else if (!strcmp(m, "playBgs")) { if (nm[0]) audio_play(AK_BGS, nm, s_obj.vol, s_obj.pitch, s_obj.pan); else audio_stop(AK_BGS); }
        else if (!strcmp(m, "playMe")) audio_play(AK_ME, nm, s_obj.vol, s_obj.pitch, s_obj.pan);
        else if (!strcmp(m, "stopBgm")) audio_stop(AK_BGM);
        else if (!strcmp(m, "stopBgs")) audio_stop(AK_BGS);
        else if (!strcmp(m, "stopMe")) audio_stop(AK_ME);
        else if (!strcmp(m, "stopSe")) audio_stop(AK_SE);
        else if (!strcmp(m, "stopAll")) { audio_stop(AK_BGM); audio_stop(AK_BGS); audio_stop(AK_ME); audio_stop(AK_SE); }
        else if (!strcmp(m, "fadeOutBgm")) audio_fadeout(AK_BGM, n ? (int)a[0] : 1);
        else if (!strcmp(m, "fadeOutBgs")) audio_fadeout(AK_BGS, n ? (int)a[0] : 1);
        else log_once(k);
        return 0;
    }
    /* entrada */
    if (IS("Input.isTriggered") || IS("Input.isPressed") || IS("Input.isRepeated")) {
        const char *b = (n > 0 && as[0]) ? as[0] : "";
        uint32_t msk = !strcmp(b, "ok") ? BTN_OK : (!strcmp(b, "cancel") || !strcmp(b, "escape") || !strcmp(b, "menu")) ? BTN_CANCEL : !strcmp(b, "shift") ? BTN_DASH :
                       !strcmp(b, "up") ? BTN_UP : !strcmp(b, "down") ? BTN_DOWN : !strcmp(b, "left") ? BTN_LEFT : !strcmp(b, "right") ? BTN_RIGHT : !strcmp(b, "control") ? BTN_FAST : 0;
        return ((IS("Input.isPressed") ? in_held : in_down) & msk) != 0;
    }
    if (IS("Graphics.width") || IS("Graphics.boxWidth")) return 1280;
    if (IS("Graphics.height") || IS("Graphics.boxHeight")) return 720;
    if (IS("Math.sqrt")) return n && a[0] >= 0 ? sqrt(a[0]) : 0;
    if (IS("Math.pow")) return n > 1 ? pow(a[0], a[1]) : 0;
    if (IS("Math.sin")) return n ? sin(a[0]) : 0;
    if (IS("Math.cos")) return n ? cos(a[0]) : 0;
    if (IS("Math.PI")) return 3.14159265358979;
    if (IS("Math.sign")) return n ? (a[0] > 0) - (a[0] < 0) : 0;
    if (IS("Math.trunc")) return n ? (double)(long long)a[0] : 0;
    if (IS("console.log") || IS("console.warn")) return 0;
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

/* objeto literal {name: 'x', volume: 90, pitch: 100, pan: 0} (AudioManager): el nombre va como texto y los numeros a s_obj */
static void parse_obj(S *s, char *name) {
    name[0] = 0; s_obj.vol = 90; s_obj.pitch = 100; s_obj.pan = 0;
    s->p++;
    for (int guard = 0; *s->p && *s->p != '}' && guard < 32; guard++) {
        ws(s);
        char key[24]; int kl = 0;
        if (*s->p == '\'' || *s->p == '"') { char b[48]; parse_strlit(s, b, 48); snprintf(key, sizeof key, "%.23s", b); }
        else { while (idchar(*s->p) && kl < 23) key[kl++] = *s->p++; key[kl] = 0; }
        ws(s); if (*s->p == ':') s->p++; ws(s);
        if (*s->p == '\'' || *s->p == '"') { char b[48]; parse_strlit(s, b, 48); if (!strcmp(key, "name")) snprintf(name, 48, "%s", b); }
        else { double v = expr(s, NULL);
               if (!strcmp(key, "volume")) s_obj.vol = (int)v; else if (!strcmp(key, "pitch")) s_obj.pitch = (int)v; else if (!strcmp(key, "pan")) s_obj.pan = (int)v; }
        ws(s); if (*s->p == ',') s->p++;
        if (!*s->p) break;
        if (*s->p != '}' && !idchar(*s->p) && *s->p != ' ' && *s->p != '\'' && *s->p != '"' && *s->p != '\n') s->p++;
    }
    if (*s->p == '}') s->p++;
}

/* argumentos: dentro de ( ) o [ ]; los arrays literales se aplanan */
static void args(S *s, char close, double *a, const char **as, char (*sb)[48], int *n) {
    ws(s);
    while (*s->p && *s->p != close) {
        if (*n >= NARG) { /* demasiados */ int d = 0; while (*s->p && !(d == 0 && *s->p == close)) { if (*s->p == '(' || *s->p == '[') d++; if (*s->p == ')' || *s->p == ']') d--; s->p++; } break; }
        if (*s->p == '[') { s->p++; args(s, ']', a, as, sb, n); if (*s->p == ']') s->p++; }
        else if (*s->p == '\'' || *s->p == '"') { parse_strlit(s, sb[*n], 48); as[*n] = sb[*n]; a[*n] = 0; (*n)++; }
        else if (*s->p == '{') { parse_obj(s, sb[*n]); a[*n] = 0; as[*n] = sb[*n]; (*n)++; }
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
        double a[NARG]; const char *as[NARG]; char sb[NARG][48]; int n = 0;
        for (;;) {
            while (idchar(*s->p) && kl < 90) key[kl++] = *s->p++;
            if (*s->p == '(') { s->p++; args(s, ')', a, as, sb, &n); if (*s->p == ')') s->p++; }
            else if (*s->p == '[') { s->p++; args(s, ']', a, as, sb, &n); if (*s->p == ']') s->p++; }
            if (*s->p == '.' && idchar(s->p[1])) { key[kl++] = '.'; s->p++; continue; }
            break;
        }
        key[kl] = 0;
        if (!n && !strchr(key, '.')) {
            ws(s);
            double *lv = loc_ref(key, false);
            if (lv) {       /* variable local: uso, = , += , -= , ++ , -- */
                if (s->p[0] == '=' && s->p[1] != '=') { s->p++; *lv = expr(s, NULL); return *lv; }
                if ((s->p[0] == '+' || s->p[0] == '-') && s->p[1] == '=') { char o = s->p[0]; s->p += 2; double v = expr(s, NULL); *lv = o == '+' ? *lv + v : *lv - v; return *lv; }
                if (s->p[0] == '+' && s->p[1] == '+') { s->p += 2; return (*lv)++; }
                if (s->p[0] == '-' && s->p[1] == '-') { s->p += 2; return (*lv)--; }
                return *lv;
            }
        }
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


/* ---- sentencias: expresiones separadas por ';' o saltos de linea, var/let/const, if/else con bloques { } ---- */
static bool kw(S *s, const char *w) {
    size_t l = strlen(w);
    if (strncmp(s->p, w, l) || idchar(s->p[l])) return false;
    s->p += l; return true;
}
/* salta una sentencia o un bloque { ... } sin ejecutarlo */
static void skip_stmt(S *s) {
    ws(s);
    if (*s->p == '{') {
        int d = 0;
        do { char ch = *s->p; if (ch == '\'' || ch == '"') { char b[48]; parse_strlit(s, b, 48); continue; } if (ch == '{') d++; if (ch == '}') d--; s->p++; } while (*s->p && d > 0);
        return;
    }
    if (kw(s, "if")) { ws(s); if (*s->p == '(') { int d = 0; do { if (*s->p == '(') d++; if (*s->p == ')') d--; s->p++; } while (*s->p && d > 0); }
                       skip_stmt(s); ws(s); if (kw(s, "else")) skip_stmt(s); return; }
    int d = 0;
    while (*s->p) {
        char ch = *s->p;
        if (ch == '\'' || ch == '"') { char b[48]; parse_strlit(s, b, 48); continue; }
        if (ch == '(' || ch == '[' || ch == '{') d++;
        if (ch == ')' || ch == ']' || ch == '}') { if (d == 0) return; d--; }
        if (d == 0 && (ch == ';' || ch == '\n')) { s->p++; return; }
        s->p++;
    }
}
static void exec_stmt(S *s);
static void exec_block(S *s) {      /* s->p en '{' */
    s->p++;
    for (int guard = 0; guard < 400; guard++) {
        ws(s);
        while (*s->p == ';') { s->p++; ws(s); }
        if (!*s->p) return;
        if (*s->p == '}') { s->p++; return; }
        const char *before = s->p;
        exec_stmt(s);
        if (s->p == before) s->p++;
    }
}
static void exec_stmt(S *s) {
    ws(s);
    if (*s->p == '{') { exec_block(s); return; }
    if (kw(s, "if")) {
        ws(s); double cnd = 0;
        if (*s->p == '(') { s->p++; cnd = expr(s, NULL); ws(s); if (*s->p == ')') s->p++; }
        if (cnd != 0) exec_stmt(s); else skip_stmt(s);
        ws(s);
        const char *save = s->p;
        if (kw(s, "else")) { if (cnd != 0) skip_stmt(s); else exec_stmt(s); }
        else s->p = save;
        return;
    }
    {   /* bucles, switch, funciones: no se ejecutan (se anota una vez) para no repetir efectos a medias */
        static const char *const NO[] = { "for", "while", "do", "switch", "function", "try" };
        for (size_t i = 0; i < sizeof NO / sizeof NO[0]; i++) if (kw(s, NO[i])) {
            log_once(NO[i]);
            ws(s); if (*s->p && *s->p != '{') { const char *q = s->p; while (*q && *q != '(' && *q != '{') q++; s->p = q; }
            if (*s->p == '(') { int d = 0; do { if (*s->p == '(') d++; if (*s->p == ')') d--; s->p++; } while (*s->p && d > 0); }
            skip_stmt(s);
            ws(s); if (kw(s, "while") || kw(s, "catch") || kw(s, "finally")) { ws(s); if (*s->p == '(') { int d = 0; do { if (*s->p == '(') d++; if (*s->p == ')') d--; s->p++; } while (*s->p && d > 0); } skip_stmt(s); }
            return;
        }
    }
    if (kw(s, "var") || kw(s, "let") || kw(s, "const")) {
        ws(s); char name[24]; int l = 0;
        while (idchar(*s->p) && l < 23) name[l++] = *s->p++;
        name[l] = 0;
        double *v = loc_ref(name, true);
        ws(s);
        if (*s->p == '=' && s->p[1] != '=') { s->p++; double x = expr(s, NULL); if (v) *v = x; }
        ws(s); if (*s->p == ';') s->p++;
        return;
    }
    const char *before = s->p;
    expr(s, NULL);
    ws(s);
    if (s->p == before) { s->p++; return; }
    if (*s->p == ';') s->p++;
    else if (*s->p && *s->p != '\n' && *s->p != '}') skip_stmt(s);    /* resto no entendido */
}

double script_eval(const char *e, const SCtx *c) {
    const char *prev = s_cur_src; s_cur_src = e;
    S s = { e, c };
    double v = expr(&s, NULL);
    s_cur_src = prev;
    return v;
}

void script_exec(const char *code, const SCtx *c) {
    if (g_devlog) devlog("SCRIPT (evento %d): %.300s", c ? c->evId : 0, code ? code : "");
    S s = { code, c };
    s_nloc = 0;
    s_cur_src = code;
    for (int guard = 0; guard < 2000; guard++) {
        ws(&s);
        while (*s.p == ';' || *s.p == '}') { s.p++; ws(&s); }
        if (!*s.p) break;
        const char *before = s.p;
        exec_stmt(&s);
        if (s.p == before) s.p++;       /* evita bucles */
    }
    s_cur_src = NULL;
}
