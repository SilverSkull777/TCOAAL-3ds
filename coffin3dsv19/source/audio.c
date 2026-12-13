// Audio: ndsp + opusfile. BGM/BGS/ME en streaming (hilo), SE en cache decodificada.
#include "tc.h"
#include <3ds.h>
#include <opus/opusfile.h>

#define SFRAMES 8192
#define NBUF 8
#define CH_BGM 0
#define CH_BGS 1
#define CH_ME 2
#define CH_SE0 3
#define NSE_CH 5

typedef struct {
    OggOpusFile *of; int ch;
    ndspWaveBuf wb[NBUF]; int16_t *buf[NBUF];
    volatile bool active, loop, finished, started;
    int64_t pos, loopStart, loopEnd;
    float vol, fadeStep; int pitch, pan;
    char name[64];
} Stream;

typedef struct { char name[64]; int16_t *pcm; int frames; uint32_t last; bool keep; } SeEnt;
#define NSE_CACHE 40
static void use_load(void);
static void use_save(void);

static bool g_ok;
static Stream S[3];
static LightLock g_lock;
static Thread g_thread;
static volatile bool g_run;
static SeEnt g_se[NSE_CACHE];
static ndspWaveBuf g_sewb[NSE_CH];
static int g_se_next;
static size_t g_se_bytes;
#define SE_MAX_BYTES (6u * 1024 * 1024)
static const JV *g_loops; static Arena g_loopArena;

int g_vol_music = 100, g_vol_se = 100;
static void set_mix(int ch, float vol, int pan) {
    float m[12] = { 0 };
    vol *= (float)(ch < CH_SE0 ? g_vol_music : g_vol_se) / 100.0f;
    float l = vol, r = vol;
    if (pan < 0) r = vol * (1.0f + (float)pan / 100.0f); else if (pan > 0) l = vol * (1.0f - (float)pan / 100.0f);
    m[0] = l; m[1] = r;
    ndspChnSetMix(ch, m);
}

static void stream_close(Stream *s) {
    if (!s->of && !s->active) return;
    ndspChnWaveBufClear(s->ch);
    ndspChnSetPaused(s->ch, false);
    ndspChnReset(s->ch);
    if (s->of) { op_free(s->of); s->of = NULL; }
    s->active = false; s->name[0] = 0;
}

static int fill(Stream *s, int16_t *dst) {
    int got = 0;
    while (got < SFRAMES) {
        int want = SFRAMES - got;
        if (s->loop && s->loopEnd > 0 && s->pos + want > s->loopEnd) want = (int)(s->loopEnd - s->pos);
        if (want <= 0) { op_pcm_seek(s->of, s->loopStart); s->pos = s->loopStart; continue; }
        int n = op_read_stereo(s->of, dst + got * 2, want * 2);
        if (n > 0) { got += n; s->pos += n; continue; }
        if (n < 0) { if (n == OP_HOLE) continue; break; }
        /* fin del archivo */
        if (s->loop) { if (op_pcm_seek(s->of, s->loopStart) != 0) break; s->pos = s->loopStart; if (s->loopEnd == 0 && got == 0 && s->loopStart == 0 && s->pos == 0) { /* evita bucle infinito en archivos vacios */ static int guard; if (++guard > 8) { guard = 0; break; } } }
        else break;
    }
    return got;
}

static void audio_thread(void *arg) {
    (void)arg;
    while (g_run) {
        LightLock_Lock(&g_lock);
        for (int k = 0; k < 3; k++) {
            Stream *s = &S[k];
            if (!s->of || !s->active) continue;
            bool anyQueued = false;
            for (int b = 0; b < NBUF; b++) {
                ndspWaveBuf *wb = &s->wb[b];
                if (wb->status == NDSP_WBUF_QUEUED || wb->status == NDSP_WBUF_PLAYING) { anyQueued = true; continue; }
                if (s->finished) continue;
                int n = fill(s, s->buf[b]);
                if (n <= 0) { s->finished = true; continue; }
                wb->nsamples = (u32)n;
                wb->data_vaddr = s->buf[b];
                DSP_FlushDataCache(s->buf[b], (u32)n * 4);
                ndspChnWaveBufAdd(s->ch, wb);
                anyQueued = true;
            }
            if (s->finished && !anyQueued) s->active = false;      /* ME terminado */
        }
        LightLock_Unlock(&g_lock);
        svcSleepThread(4 * 1000 * 1000LL);
    }
}

/* ---- tiempo de CPU en el nucleo 1 (para el hilo de audio) ----
   El .3dsx lo consigue solo con 70. En el .cia ese valor puede ser rechazado, asi que se prueba 70, 50 y 30 y se anota en el log
   que paso. Como una vez en una consola esto crasheo el HOME Menu, hay una guarda: perf.dat vale 1 mientras se esta usando y 2
   tras cerrar bien; si al arrancar vale 1 (la vez anterior no termino bien) se desactiva solo (3). Borra perf.dat para reintentar. */
#define PERF_FILE ROOT "perf.dat"
static bool g_limit_on;
static int perf_state_read(void) { FILE *f = fopen(PERF_FILE, "rb"); int v = 0; if (f) { v = fgetc(f); fclose(f); } return v == EOF ? 0 : v; }
static void perf_state_write(int v) { FILE *f = fopen(PERF_FILE, "wb"); if (f) { fputc(v, f); fclose(f); } }
static void perf_request_core1(void) {
    static const int LIM[3] = { 70, 50, 30 };
    const bool hb = envIsHomebrew();
    if (!hb) {
        int ps = perf_state_read();
        if (ps == 1) { perf_state_write(3); logf_("RENDIMIENTO: la sesion anterior no se cerro bien con tiempo del nucleo 1: se desactiva (borra perf.dat para reintentar)"); return; }
        if (ps == 3) return;
    }
    for (int i = 0; i < 3 && !g_limit_on; i++) {
        Result r = APT_SetAppCpuTimeLimit((u32)LIM[i]);
        if (R_FAILED(r)) logf_("RENDIMIENTO: APT_SetAppCpuTimeLimit(%d) rechazado (0x%08X)", LIM[i], (unsigned)r);
        if (!R_FAILED(r)) g_limit_on = true;
        if (hb) break;                       /* el .3dsx siempre se ha quedado con el primero */
    }
    if (g_limit_on && !hb) perf_state_write(1);
}

void audio_init(void) {
    LightLock_Init(&g_lock);
    if (R_FAILED(ndspInit())) { logf_("AUDIO: ndspInit fallo (falta dspfirm.cdc?)"); g_ok = false; return; }
    ndspSetOutputMode(NDSP_OUTPUT_STEREO);
    for (int k = 0; k < 3; k++) {
        S[k].ch = k;
        for (int b = 0; b < NBUF; b++) S[k].buf[b] = (int16_t *)linearAlloc(SFRAMES * 4);
        if (!S[k].buf[0] || !S[k].buf[1] || !S[k].buf[2]) { logf_("AUDIO: sin memoria lineal"); g_ok = false; return; }
    }
    size_t n = 0;
    char *b = read_file(ROOT "audio_loops.json", &n);
    if (b) { g_loops = json_parse(&g_loopArena, b, n); free(b); }
    g_ok = true;
    use_load();
    g_run = true;
    perf_request_core1();
    g_thread = threadCreate(audio_thread, NULL, 64 * 1024, 0x18, 1, false);
    if (!g_thread) {      /* sin nucleo 1: el hilo comparte el nucleo del juego */
        g_thread = threadCreate(audio_thread, NULL, 64 * 1024, 0x30, -2, false);
    }
    if (!g_thread) { logf_("AUDIO: no se pudo crear el hilo"); g_ok = false; }
}

void audio_exit(void) {
    use_save();
    if (g_limit_on && !envIsHomebrew()) perf_state_write(2);      /* cierre limpio: la guarda de perf.dat queda en "bien" */
    if (!g_ok) return;
    g_run = false;
    if (g_thread) { threadJoin(g_thread, U64_MAX); threadFree(g_thread); }
    LightLock_Lock(&g_lock);
    for (int k = 0; k < 3; k++) { stream_close(&S[k]); for (int b = 0; b < NBUF; b++) linearFree(S[k].buf[b]); }
    LightLock_Unlock(&g_lock);
    for (int i = 0; i < NSE_CACHE; i++) if (g_se[i].pcm) linearFree(g_se[i].pcm);
    ndspExit();
    g_ok = false;
}
bool audio_ok(void) { return g_ok; }
void audio_set_volume(int music, int se) {
    g_vol_music = music < 0 ? 0 : music > 100 ? 100 : music; g_vol_se = se < 0 ? 0 : se > 100 ? 100 : se;
    if (!g_ok) return;
    for (int k = 0; k < 3; k++) if (S[k].active) set_mix(S[k].ch, S[k].vol, S[k].pan);
}

static const char *kdir(int kind) { return kind == AK_BGM ? "bgm" : kind == AK_BGS ? "bgs" : kind == AK_ME ? "me" : "se"; }

static void play_stream_at(int k, const char *name, int vol, int pitch, int pan, int64_t at);
static void play_stream(int k, const char *name, int vol, int pitch, int pan) { play_stream_at(k, name, vol, pitch, pan, 0); }
static void play_stream_at(int k, const char *name, int vol, int pitch, int pan, int64_t at) {
    Stream *s = &S[k];
    LightLock_Lock(&g_lock);
    if (s->active && !s->finished && !strcmp(s->name, name) && k != CH_ME) {      /* misma pista: solo volumen */
        s->vol = (float)vol / 100.0f; s->fadeStep = 0; set_mix(s->ch, s->vol, pan);
        LightLock_Unlock(&g_lock);
        return;
    }
    stream_close(s);
    char path[200];
    snprintf(path, sizeof path, ROOT "audio/%s/%s.opus", kdir(k == CH_BGM ? AK_BGM : k == CH_BGS ? AK_BGS : AK_ME), name);
    int err = 0;
    s->of = op_open_file(path, &err);
    if (!s->of) { logf_("AUDIO: no se pudo abrir %s (err %d)", path, err); LightLock_Unlock(&g_lock); return; }
    snprintf(s->name, sizeof s->name, "%s", name);
    s->pos = 0; s->loopStart = 0; s->loopEnd = 0; s->finished = false;
    s->loop = (k != CH_ME);
    if (s->loop && g_loops) {
        char key[96]; snprintf(key, sizeof key, "%s/%s", k == CH_BGM ? "bgm" : "bgs", name);
        const JV *e = jget(g_loops, key);
        if (e) { s->loopStart = (int64_t)(jnum(jget(e, "start_sec"), 0) * 48000.0); double ln = jnum(jget(e, "length_sec"), 0); if (ln > 0) s->loopEnd = s->loopStart + (int64_t)(ln * 48000.0); }
    }
    s->vol = (float)vol / 100.0f; s->fadeStep = 0; s->pitch = pitch; s->pan = pan;
    if (at > 0) {          /* reanudar por donde iba (Resume BGM / cargar partida) */
        if (s->loopEnd > 0 && at >= s->loopEnd) at = s->loopStart;
        if (op_pcm_seek(s->of, at) == 0) s->pos = at;
    }
    ndspChnReset(s->ch);
    ndspChnSetInterp(s->ch, NDSP_INTERP_LINEAR);
    ndspChnSetFormat(s->ch, NDSP_FORMAT_STEREO_PCM16);
    ndspChnSetRate(s->ch, 48000.0f * (float)(pitch > 0 ? pitch : 100) / 100.0f);
    set_mix(s->ch, s->vol, pan);
    for (int b = 0; b < NBUF; b++) { memset(&s->wb[b], 0, sizeof s->wb[b]); s->wb[b].status = NDSP_WBUF_DONE; }
    s->active = true;
    if (k == CH_ME) ndspChnSetPaused(S[CH_BGM].ch, true);
    LightLock_Unlock(&g_lock);
}

/* ---- SE mas usados: se anotan cuantas veces suena cada uno y se guardan en se_used.txt al salir; la proxima vez se cargan en la pantalla de
   carga, asi no hay que leer y decodificar un SE de la SD justo cuando suena (eso cortaba la musica al pasar dialogos en el .cia). ---- */
#define NUSE 96
typedef struct { char name[56]; uint32_t n; } UseEnt;
static UseEnt g_use[NUSE]; static int g_nuse;
static void use_note(const char *name) {
    for (int i = 0; i < g_nuse; i++) if (!strcmp(g_use[i].name, name)) { g_use[i].n++; return; }
    if (g_nuse < NUSE && strlen(name) < sizeof g_use[0].name) { snprintf(g_use[g_nuse].name, sizeof g_use[0].name, "%s", name); g_use[g_nuse++].n = 1; }
}
static void use_load(void) {
    FILE *f = fopen(ROOT "se_used.txt", "r");
    if (!f) return;
    char line[128];
    while (fgets(line, sizeof line, f) && g_nuse < NUSE) {
        unsigned n = 0; char nm[56];
        if (sscanf(line, "%u %55[^\r\n]", &n, nm) == 2 && n > 0) { snprintf(g_use[g_nuse].name, sizeof g_use[0].name, "%s", nm); g_use[g_nuse++].n = n; }
    }
    fclose(f);
}
static void use_sort(void) {
    for (int i = 1; i < g_nuse; i++) { UseEnt t = g_use[i]; int j = i - 1; while (j >= 0 && g_use[j].n < t.n) { g_use[j + 1] = g_use[j]; j--; } g_use[j + 1] = t; }
}
static void use_save(void) {
    if (g_nuse <= 0) return;
    use_sort();
    FILE *f = fopen(ROOT "se_used.txt", "w");
    if (!f) return;
    for (int i = 0; i < g_nuse; i++) fprintf(f, "%u %s\n", (unsigned)g_use[i].n, g_use[i].name);
    fclose(f);
}

static int16_t *se_load(const char *name, int *frames) {
    for (int i = 0; i < NSE_CACHE; i++) if (g_se[i].pcm && !strcmp(g_se[i].name, name)) { g_se[i].last = g_frames; *frames = g_se[i].frames; return g_se[i].pcm; }
    char path[200];
    snprintf(path, sizeof path, ROOT "audio/se/%s.opus", name);
    int err = 0;
    OggOpusFile *of = op_open_file(path, &err);
    if (!of) { logf_("AUDIO: no se pudo abrir %s (err %d)", path, err); return NULL; }
    int64_t total = op_pcm_total(of, -1);
    if (total <= 0 || total > 48000 * 8) total = 48000 * 8;
    int16_t *pcm = (int16_t *)linearAlloc((size_t)total * 4);
    if (!pcm) {      /* liberar el SE mas antiguo y reintentar */
        int old = -1; uint32_t al = 0;
        for (int i = 0; i < NSE_CACHE; i++) if (g_se[i].pcm && !g_se[i].keep && g_frames - g_se[i].last > al && g_frames - g_se[i].last > 600) { al = g_frames - g_se[i].last; old = i; }
        if (old >= 0) { g_se_bytes -= (size_t)g_se[old].frames * 4; linearFree(g_se[old].pcm); g_se[old].pcm = NULL; pcm = (int16_t *)linearAlloc((size_t)total * 4); }
        if (!pcm) { op_free(of); return NULL; }
    }
    int64_t got = 0;
    while (got < total) {
        int n = op_read_stereo(of, pcm + got * 2, (int)((total - got) * 2));
        if (n <= 0) { if (n == OP_HOLE) continue; break; }
        got += n;
    }
    op_free(of);
    DSP_FlushDataCache(pcm, (u32)got * 4);
    /* respetar el tope de memoria del cache: expulsar los mas antiguos que no suenen ahora */
    while (g_se_bytes + (size_t)got * 4 > SE_MAX_BYTES) {
        int old = -1; uint32_t al = 0;
        for (int i = 0; i < NSE_CACHE; i++) if (g_se[i].pcm && !g_se[i].keep && g_frames - g_se[i].last > al && g_frames - g_se[i].last > 600) { al = g_frames - g_se[i].last; old = i; }
        if (old < 0) break;
        g_se_bytes -= (size_t)g_se[old].frames * 4; linearFree(g_se[old].pcm); g_se[old].pcm = NULL;
    }
    int slot = -1; uint32_t oldest = 0xFFFFFFFFu;
    for (int i = 0; i < NSE_CACHE; i++) { if (!g_se[i].pcm) { slot = i; break; } if (!g_se[i].keep && g_se[i].last < oldest && g_frames - g_se[i].last > 600) { oldest = g_se[i].last; slot = i; } }
    if (slot < 0) { for (int i = 0; i < NSE_CACHE; i++) if (!g_se[i].keep) { slot = i; break; } }
    if (slot < 0) { linearFree(pcm); return NULL; }
    if (g_se[slot].pcm) { g_se_bytes -= (size_t)g_se[slot].frames * 4; linearFree(g_se[slot].pcm); }
    g_se_bytes += (size_t)got * 4;
    snprintf(g_se[slot].name, sizeof g_se[slot].name, "%s", name);
    g_se[slot].pcm = pcm; g_se[slot].frames = (int)got; g_se[slot].last = g_frames;
    *frames = (int)got;
    return pcm;
}

void audio_play(int kind, const char *name, int vol, int pitch, int pan) {
    if (g_devlog) devlog("SONIDO: %s \"%s\" vol %d tono %d pan %d", kind == AK_BGM ? "BGM" : kind == AK_BGS ? "BGS" : kind == AK_ME ? "ME" : "SE", name ? name : "", vol, pitch, pan);
    if (!g_ok || !name || !name[0]) return;
    if (kind == AK_BGM) play_stream(CH_BGM, name, vol, pitch, pan);
    else if (kind == AK_BGS) play_stream(CH_BGS, name, vol, pitch, pan);
    else if (kind == AK_ME) play_stream(CH_ME, name, vol, pitch, pan);
    else {
        int frames = 0;
        use_note(name);
        int16_t *pcm = se_load(name, &frames);
        if (!pcm || frames <= 0) return;
        int ch = CH_SE0 + (g_se_next++ % NSE_CH);
        ndspWaveBuf *wb = &g_sewb[ch - CH_SE0];
        ndspChnWaveBufClear(ch);
        ndspChnReset(ch);
        ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
        ndspChnSetFormat(ch, NDSP_FORMAT_STEREO_PCM16);
        ndspChnSetRate(ch, 48000.0f * (float)(pitch > 0 ? pitch : 100) / 100.0f);
        set_mix(ch, (float)vol / 100.0f, pan);
        memset(wb, 0, sizeof *wb);
        wb->data_vaddr = pcm; wb->nsamples = (u32)frames;
        ndspChnWaveBufAdd(ch, wb);
    }
}

void audio_stop(int kind) {
    if (g_devlog) devlog("SONIDO: para %s", kind == AK_BGM ? "BGM" : kind == AK_BGS ? "BGS" : kind == AK_ME ? "ME" : "SE");
    if (!g_ok) return;
    if (kind == AK_SE) { for (int i = 0; i < NSE_CH; i++) { ndspChnWaveBufClear(CH_SE0 + i); } return; }
    int k = kind == AK_BGM ? CH_BGM : kind == AK_BGS ? CH_BGS : CH_ME;
    LightLock_Lock(&g_lock);
    stream_close(&S[k]);
    if (k == CH_ME) ndspChnSetPaused(S[CH_BGM].ch, false);
    LightLock_Unlock(&g_lock);
}

void audio_fadeout(int kind, int secs) {
    if (!g_ok || kind > AK_ME) return;
    int k = kind == AK_BGM ? CH_BGM : kind == AK_BGS ? CH_BGS : CH_ME;
    if (secs <= 0) { audio_stop(kind); return; }
    S[k].fadeStep = S[k].vol / (float)(secs * 60);
}
bool audio_me_playing(void) { return g_ok && S[CH_ME].active; }

/* Que suena ahora en BGM/BGS y por donde va. La posicion leida va por delante de lo que se oye (lo que esta en los
   buffers); se resta lo encolado para que al reanudar no salte. */
bool audio_current(int kind, AudioMem *m) {
    memset(m, 0, sizeof *m);
    if (!g_ok || (kind != AK_BGM && kind != AK_BGS)) return false;
    Stream *s = &S[kind == AK_BGM ? CH_BGM : CH_BGS];
    LightLock_Lock(&g_lock);
    bool on = s->active && s->of && s->name[0] && s->fadeStep <= 0;
    if (on) {
        snprintf(m->name, sizeof m->name, "%s", s->name);
        m->vol = (int)(s->vol * 100.0f + 0.5f); m->pitch = s->pitch > 0 ? s->pitch : 100; m->pan = s->pan;
        int64_t q = 0;
        for (int b = 0; b < NBUF; b++) if (s->wb[b].status == NDSP_WBUF_QUEUED || s->wb[b].status == NDSP_WBUF_PLAYING) q += s->wb[b].nsamples;
        int64_t p = s->pos - q;
        if (p < 0) p = 0;
        m->pos = p;
    }
    LightLock_Unlock(&g_lock);
    return on;
}
void audio_play_at(int kind, const AudioMem *m) {
    if (!g_ok || !m || !m->name[0] || (kind != AK_BGM && kind != AK_BGS)) return;
    int k = kind == AK_BGM ? CH_BGM : CH_BGS;
    Stream *s = &S[k];
    LightLock_Lock(&g_lock);
    bool same = s->active && !s->finished && !strcmp(s->name, m->name);
    LightLock_Unlock(&g_lock);
    play_stream_at(k, m->name, m->vol, m->pitch, m->pan, same ? 0 : m->pos);      /* si ya suena, solo el volumen (no se reinicia) */
}

void audio_update(void) {
    if (!g_ok) return;
    for (int k = 0; k < 3; k++) {
        Stream *s = &S[k];
        if (s->active && s->fadeStep > 0) {
            s->vol -= s->fadeStep;
            if (s->vol <= 0) { s->fadeStep = 0; audio_stop(k == CH_BGM ? AK_BGM : k == CH_BGS ? AK_BGS : AK_ME); }
            else set_mix(s->ch, s->vol, s->pan);
        }
    }
    static bool meWas;
    bool me = S[CH_ME].active;
    if (meWas && !me) {
        LightLock_Lock(&g_lock);
        if (S[CH_ME].of) { op_free(S[CH_ME].of); S[CH_ME].of = NULL; }
        ndspChnSetPaused(S[CH_BGM].ch, false);
        LightLock_Unlock(&g_lock);
    }
    meWas = me;
}

void audio_preload_se(const char *name) {
    if (!g_ok || !name || !name[0]) return;
    int fr = 0; int16_t *p = se_load(name, &fr);
    if (!p) return;
    for (int i = 0; i < NSE_CACHE; i++) if (g_se[i].pcm == p) g_se[i].keep = true;
}

void audio_preload_used(void (*tick)(float), float p0, float p1) {
    if (!g_ok) return;
    use_sort();
    int want = 0; for (int i = 0; i < g_nuse && want < 16; i++) if (g_use[i].n >= 2) want++;
    for (int i = 0, k = 0; i < g_nuse && k < want; i++) {
        if (g_use[i].n < 2) continue;
        int fr = 0; int16_t *p = se_load(g_use[i].name, &fr);
        if (p) for (int j = 0; j < NSE_CACHE; j++) if (g_se[j].pcm == p) g_se[j].keep = true;
        k++;
        if (tick) tick(p0 + (p1 - p0) * (float)k / (float)want);
    }
}
