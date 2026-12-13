// The Coffin of Andy and Leyley - port personal para Nintendo 3DS (motor propio)
#include "tc.h"
#include <3ds.h>
#include <malloc.h>
#include <sys/stat.h>

uint32_t in_down, in_held;
bool g_tdown; int g_tx, g_ty;

static uint32_t map_keys(uint32_t k) {
    uint32_t m = 0;
    if (k & KEY_A) m |= BTN_OK;
    if (k & KEY_B) m |= BTN_CANCEL;
    if (k & (KEY_X | KEY_START)) m |= BTN_MENU;
    if (k & (KEY_Y | KEY_L)) m |= BTN_DASH;
    if (k & KEY_R) m |= BTN_FAST;
    return m;
}
static uint32_t map_dirs(uint32_t k, circlePosition cp) {
    uint32_t m = 0;
    if (k & KEY_DUP) m |= BTN_UP;
    if (k & KEY_DDOWN) m |= BTN_DOWN;
    if (k & KEY_DLEFT) m |= BTN_LEFT;
    if (k & KEY_DRIGHT) m |= BTN_RIGHT;
    if (cp.dy > 60) m |= BTN_UP;
    if (cp.dy < -60) m |= BTN_DOWN;
    if (cp.dx < -60) m |= BTN_LEFT;
    if (cp.dx > 60) m |= BTN_RIGHT;
    return m;
}

/* ------------------------------------------------------------ pantalla inferior */
static float s_fps, s_cpu, s_gpu, s_cpuAvg, s_gpuAvg, s_sl3d;
static uint32_t s_fcount; static u64 s_ftime;

static void bar(float x, float y, float w, float pct, uint32_t col) {
    if (pct < 0) pct = 0;
    if (pct > 100) pct = 100;
    gfx_rect(x, y, w, 7, RGBA(50, 50, 60, 255));
    gfx_rect(x, y, w * pct / 100.0f, 7, col);
}

static char st[10][96];
static void draw_stats(void) {
    char *b;
    if (g_frames % 15 == 1 || !st[0][0]) {
        snprintf(st[0], 96, "FPS: %.0f", s_fps);
        snprintf(st[1], 96, "CPU: %3.0f%%", s_cpuAvg);
        snprintf(st[2], 96, "GPU: %3.0f%%", s_gpuAvg);
        struct mallinfo mi = mallinfo();
        snprintf(st[3], 96, "RAM heap: %.1f MB   lineal libre: %.1f MB", (float)mi.uordblks / 1048576.0f, (float)linearSpaceFree() / 1048576.0f);
        snprintf(st[4], 96, "Texturas: %d   Audio: %s   Mapa: %d", gfx_tex_count(), audio_ok() ? "ok" : "NO", W.loaded ? W.mapId : 0);
        int unk = 0; for (int i = 0; i < 512; i++) unk += g_unknown_cmds[i];
        snprintf(st[5], 96, "Comandos sin soporte: %d", unk);
    }
    float linFree = (float)linearSpaceFree() / 1048576.0f;
    int unk = 0; for (int i = 0; i < 512; i++) unk += g_unknown_cmds[i];
    (void)b;
    gfx_text(8, 0, 0.5f, RGBA(255, 220, 120, 255), tr("The Coffin of Andy and Leyley"));
    gfx_text(8, 13, 0.4f, RGBA(200, 170, 110, 255), tr("3DS port by SilverSkull777"));
    gfx_text(250, 24, 0.45f, s_sl3d > 0 ? RGBA(120, 255, 120, 255) : RGBA(160, 160, 160, 255), s_sl3d > 0 ? tr("3D: on") : tr("3D: raise the 3D slider"));
    gfx_text(8, 24, 0.5f, s_fps >= 55 ? RGBA(120, 255, 120, 255) : s_fps >= 30 ? RGBA(255, 255, 120, 255) : RGBA(255, 120, 120, 255), st[0]);
    gfx_text(8, 44, 0.5f, RGBA(255, 255, 255, 255), st[1]);
    bar(100, 49, 210, s_cpuAvg, RGBA(90, 180, 255, 255));
    gfx_text(8, 64, 0.5f, RGBA(255, 255, 255, 255), st[2]);
    bar(100, 69, 210, s_gpuAvg, RGBA(255, 140, 90, 255));
    gfx_text(8, 88, 0.45f, RGBA(255, 255, 255, 255), st[3]);
    bar(8, 106, 304, linFree * 100.0f / 32.0f, RGBA(120, 220, 140, 255));
    gfx_text(8, 122, 0.45f, RGBA(200, 200, 255, 255), st[4]);
    gfx_text(8, 138, 0.45f, unk ? RGBA(255, 160, 120, 255) : RGBA(160, 160, 160, 255), st[5]);
    gfx_text(8, 164, 0.42f, RGBA(180, 180, 180, 255), tr("A: accept / talk     B: cancel / menu"));
    gfx_text(8, 180, 0.42f, RGBA(180, 180, 180, 255), tr("Y or L (hold): run    R (hold): skip text"));
    gfx_text(8, 196, 0.42f, RGBA(180, 180, 180, 255), tr("X or START: menu (items, save, load)"));
    gfx_text(8, 216, 0.4f, RGBA(120, 120, 120, 255), tr("Personal 3DS port by SilverSkull777 - log: 3ds/coffin/log.txt"));
}

static void fatal_screen(const char *msg) {
    while (aptMainLoop()) {
        hidScanInput();
        if (hidKeysDown() & (KEY_START | KEY_A)) break;
        gfx_frame_begin();
        gfx_target(0);
        gfx_text(10, 20, 0.5f, RGBA(255, 120, 120, 255), tr("Can't start the game"));
        gfx_text(10, 50, 0.45f, RGBA(255, 255, 255, 255), msg);
        gfx_text(10, 200, 0.45f, RGBA(200, 200, 200, 255), tr("Press START to exit"));
        gfx_target(1);
        gfx_frame_end();
    }
}

int main(void) {
    /* El .cia, a diferencia del .3dsx lanzado desde Homebrew Launcher, NO tiene permiso de tiempo en el nucleo 1:
       sin esto el hilo de audio caia al nucleo 0 y competia con el juego (40 fps en vez de 60). */
#ifdef CIA_PERF
    APT_SetAppCpuTimeLimit(30);
#endif
    mkdir("sdmc:/3ds", 0777); mkdir(ROOT, 0777);
    logf_("---- inicio (port %s, %s) ----", PORT_VERSION, envIsHomebrew() ? "3dsx" : "cia");
    gfx_init();
    gfx_font_init();
    if (!db_load()) { fatal_screen(tr("Missing sdmc:/3ds/coffin/data/System.json. Copy the coffin3ds_out folder there.")); gfx_exit(); return 0; }
    if (!text_load(ROOT "text.json")) logf_("text.json no se pudo cargar: los dialogos saldran vacios");
    state_reset();
    audio_init();
    scene_preload(NULL);             /* carga y fija en silencio lo del menu y del titulo (sin pantalla de carga) */
    scene_init();                    /* aqui empieza la musica del titulo */
    log_set_buffered(true);
    s_ftime = osGetTime();
    u64 tickHz = SYSCLOCK_ARM11;

    while (aptMainLoop() && !g_quit) {
        u64 t0 = svcGetSystemTick();
        hidScanInput();
        circlePosition cp; hidCircleRead(&cp);
        uint32_t kd = hidKeysDown(), kh = hidKeysHeld();
        { touchPosition tp; hidTouchRead(&tp); g_tdown = (kd & KEY_TOUCH) != 0; if (g_tdown) { g_tx = tp.px; g_ty = tp.py; } }
        uint32_t dirsNow = map_dirs(kh, cp);
        in_held = map_keys(kh) | dirsNow;
        in_down = map_keys(kd);
        if (g_bottom_mode == 1 && (kd & KEY_TOUCH) && ui_msg_waiting()) in_down |= BTN_OK;   /* tocar la pantalla de abajo avanza el dialogo */
        /* direcciones: un pulso al pulsar y repeticion suave al mantener (cruceta y stick) */
        static uint32_t prevDirs; static int hold[4];
        static const uint32_t DB[4] = { BTN_UP, BTN_DOWN, BTN_LEFT, BTN_RIGHT };
        for (int i = 0; i < 4; i++) {
            if (dirsNow & DB[i]) {
                if (!(prevDirs & DB[i])) { hold[i] = 0; in_down |= DB[i]; }
                else if (++hold[i] >= 22 && (hold[i] - 22) % 6 == 0) in_down |= DB[i];
            } else hold[i] = 0;
        }
        prevDirs = dirsNow;

        scene_update();
        audio_update();
        g_frames++;
        u64 t1 = svcGetSystemTick();

        float sl = osGet3DSliderState();
        bool s3d = sl > 0.04f;
        gfxSet3D(s3d);
        s_sl3d = s3d ? sl : 0.0f;
        gfx_frame_begin();
        tex_flush_unused();
        gfx_stereo(s_sl3d);
        gfx_target_eye(0);
        scene_render();
        if (s3d) { gfx_target_eye(1); scene_render(); }
        gfx_target(1);
        if (g_bottom_mode == 1) { scene_render_bottom(); ui_draw_bottom(); } else draw_stats();
        u64 t2 = svcGetSystemTick();
        gfx_frame_end();

        float frameMs = 1000.0f / 60.0f;
        float logicMs = (float)(t1 - t0) * 1000.0f / (float)tickHz;
        float drawMs = (float)(t2 - t1) * 1000.0f / (float)tickHz;
        s_cpu = (logicMs + drawMs) / frameMs * 100.0f;
        s_gpu = gfx_gpu_ms() / frameMs * 100.0f;
        if (g_frames % 300 == 0) { log_flush(); devlog_flush(); }
        if (g_devlog && g_frames % 600 == 0) devlog("RENDIMIENTO: %.1f fps, CPU %.0f%%, GPU %.0f%%, escena %d", s_fps, s_cpuAvg, s_gpuAvg, g_scene);
        s_cpuAvg += (s_cpu - s_cpuAvg) * 0.05f;
        s_gpuAvg += (s_gpu - s_gpuAvg) * 0.05f;
        s_fcount++;
        u64 now = osGetTime();
        if (now - s_ftime >= 1000) { s_fps = (float)s_fcount * 1000.0f / (float)(now - s_ftime); s_fcount = 0; s_ftime = now; }
    }
    ui_log_flush();
    devlog_set(false);
    audio_exit();
    log_set_buffered(false);
    gfx_exit();
    return 0;
}
