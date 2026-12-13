// Nucleo: comun, JSON, textos, estado del juego, base de datos, guardado
#include "tc.h"
#include <strings.h>
#include <ctype.h>
#include <3ds.h>
#include <stdarg.h>

/* ============================================================ comun */
/* log.txt: al arrancar cada linea se escribe y se vacia en el momento (por si algo falla); una vez en el bucle del juego (log_set_buffered)
   las lineas se acumulan en memoria y se escriben juntas cada pocos segundos: cada fflush en la SD cuesta decenas de ms, bloquea al
   resto del sistema y competia con la lectura de la musica. */
static bool s_logbuf_on; static char s_lb[6144]; static int s_lbn;
static FILE *s_logf; static int s_logfail, s_loglines;
static FILE *log_file(void) {
    if (!s_logf && !s_logfail) {
        s_logf = fopen(ROOT "log.txt", "a");
        if (s_logf && (fseek(s_logf, 0, SEEK_END), ftell(s_logf)) > 24 * 1024) { fclose(s_logf); s_logf = fopen(ROOT "log.txt", "w"); }      /* el log no crece sin limite: se empieza de nuevo al pasar de 24 KB */
        if (!s_logf) s_logfail = 1;
    }
    return s_logf;
}
void log_flush(void) {
    FILE *f = log_file();
    if (f && s_lbn > 0) { fwrite(s_lb, 1, (size_t)s_lbn, f); fflush(f); }
    s_lbn = 0;
}
void log_set_buffered(bool on) { if (!on) log_flush(); s_logbuf_on = on; }
void logf_(const char *fmt, ...) {
    if (g_devlog) { char t[320]; va_list aq; va_start(aq, fmt); vsnprintf(t, sizeof t, fmt, aq); va_end(aq); devlog("LOG: %s", t); }
    FILE *f = log_file();
    if (!f) return;
    if (s_loglines > 150) return;            /* tope por sesion */
    if (++s_loglines == 151) { fputs("---- registro limitado a 150 lineas ----\n", f); fflush(f); return; }
    char line[320];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(line, sizeof line - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    if (!s_logbuf_on) { fwrite(line, 1, (size_t)n, f); fflush(f); return; }
    if (s_lbn + n >= (int)sizeof s_lb) log_flush();
    memcpy(s_lb + s_lbn, line, (size_t)n); s_lbn += n;
}

/* ============================================================ Dev log (opcion en Ajustes)
   devlog.txt aparte del log normal: cuenta TODO lo que pasa (comandos de evento con sus parametros, imagenes, retratos,
   mensajes, scripts, sonido, transferencias, guardado...) con el fotograma y el mapa en cada linea. Se escribe en bloques
   (memoria -> SD cada ~5 s o al llenarse) para no frenar el juego, y se corta a los 4 MB por sesion. */
bool g_devlog;
static FILE *s_dvf; static char s_dvb[131072]; static int s_dvn; static long s_dvsize; static bool s_dvfull;
static void dv_write(void) {
    if (s_dvf && s_dvn > 0) { fwrite(s_dvb, 1, (size_t)s_dvn, s_dvf); fflush(s_dvf); s_dvsize += s_dvn; }
    s_dvn = 0;
}
void devlog_flush(void) { dv_write(); }
void devlog_set(bool on) {
    if (on == g_devlog) return;
    if (!on) { devlog("---- Dev log desactivado ----"); dv_write(); if (s_dvf) fclose(s_dvf); s_dvf = NULL; g_devlog = false; return; }
    s_dvf = fopen(ROOT "devlog.txt", "w");          /* cada sesion empieza el archivo de cero */
    s_dvsize = 0; s_dvfull = false; s_dvn = 0;
    g_devlog = s_dvf != NULL;
    if (g_devlog) devlog("---- Dev log (port %s) ----", PORT_VERSION);
}
void devlog(const char *fmt, ...) {
    if (!g_devlog || !s_dvf || s_dvfull) return;
    char line[512];
    int h = snprintf(line, sizeof line, "[f%06lu m%03d] ", (unsigned long)g_frames, W.mapId);
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(line + h, sizeof line - (size_t)h - 1, fmt, ap);
    va_end(ap);
    if (n < 0) return;
    n += h; if (n > (int)sizeof line - 2) n = (int)sizeof line - 2;
    line[n++] = '\n';
    if (s_dvsize + s_dvn + n > 4L * 1024 * 1024) {
        const char *m = "---- Dev log: limite de 4 MB alcanzado (reinicia el juego para seguir) ----\n";
        dv_write(); if (s_dvf) { fputs(m, s_dvf); fflush(s_dvf); } s_dvfull = true; return;
    }
    if (s_dvn + n >= (int)sizeof s_dvb) dv_write();
    memcpy(s_dvb + s_dvn, line, (size_t)n); s_dvn += n;
}
/* resumen corto de un valor JSON (parametros de comandos) */
static void jb(const JV *v, char *o, int cap, int *p) {
    if (*p >= cap - 1) return;
    #define PUT(...) do { int k = snprintf(o + *p, (size_t)(cap - *p), __VA_ARGS__); if (k > 0) *p += k; if (*p > cap - 1) *p = cap - 1; } while (0)
    if (!v) { PUT("null"); return; }
    switch (v->t) {
        case J_NULL: PUT("null"); break;
        case J_FALSE: PUT("false"); break;
        case J_TRUE: PUT("true"); break;
        case J_NUM: if (v->u.num == (double)(long)v->u.num) PUT("%ld", (long)v->u.num); else PUT("%g", v->u.num); break;
        case J_STR: PUT("\"%.80s\"", v->u.s ? v->u.s : ""); break;
        case J_ARR: PUT("["); for (uint32_t i = 0; i < v->n && *p < cap - 2; i++) { if (i) PUT(","); jb(&v->u.items[i], o, cap, p); } PUT("]"); break;
        case J_OBJ: PUT("{"); for (uint32_t i = 0; i < v->n && *p < cap - 2; i++) { if (i) PUT(","); PUT("%s:", v->u.items[i].key ? v->u.items[i].key : "?"); jb(&v->u.items[i], o, cap, p); } PUT("}"); break;
    }
    #undef PUT
}
const char *jv_brief(const JV *v, char *buf, int cap) { int p = 0; buf[0] = 0; jb(v, buf, cap, &p); return buf; }

char *read_file(const char *path, size_t *len) {
    FILE *f = fopen(path, "rb");
    if (!f) return NULL;
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    if (n < 0) { fclose(f); return NULL; }
    char *b = (char *)malloc((size_t)n + 1);
    if (!b) { fclose(f); return NULL; }
    size_t r = fread(b, 1, (size_t)n, f);
    fclose(f);
    b[r] = 0;
    if (len) *len = r;
    return b;
}

/* ============================================================ json */
struct Chunk { Chunk *next; size_t cap, used; char data[] __attribute__((aligned(8))); };

static void *arena_alloc(Arena *a, size_t n) {
    n = (n + 7) & ~(size_t)7;
    if (!a->head || a->head->used + n > a->head->cap) {
        size_t cap = n > 262144 ? n : 262144;
        Chunk *c = (Chunk *)malloc(sizeof(Chunk) + cap);
        if (!c) return NULL;
        c->next = a->head; c->cap = cap; c->used = 0;
        a->head = c;
    }
    void *p = a->head->data + a->head->used;
    a->head->used += n;
    return p;
}

void arena_free(Arena *a) {
    Chunk *c = a->head;
    while (c) { Chunk *n = c->next; free(c); c = n; }
    a->head = NULL;
}

typedef struct { const char *p, *end; Arena *a; JV *st; size_t sn, scap; int err; } P;

static void skipws(P *p) {
    while (p->p < p->end && (*p->p == ' ' || *p->p == '\n' || *p->p == '\r' || *p->p == '\t')) p->p++;
}

static void push(P *p, const JV *v) {
    if (p->sn == p->scap) {
        size_t nc = p->scap ? p->scap * 2 : 256;
        JV *ns = (JV *)realloc(p->st, nc * sizeof(JV));
        if (!ns) { p->err = 1; return; }
        p->st = ns; p->scap = nc;
    }
    p->st[p->sn++] = *v;
}

static int hex4(const char *s) {
    int v = 0;
    for (int i = 0; i < 4; i++) {
        char c = s[i]; v <<= 4;
        if (c >= '0' && c <= '9') v |= c - '0';
        else if (c >= 'a' && c <= 'f') v |= c - 'a' + 10;
        else if (c >= 'A' && c <= 'F') v |= c - 'A' + 10;
        else return -1;
    }
    return v;
}

static char *put_utf8(char *o, unsigned cp) {
    if (cp < 0x80) *o++ = (char)cp;
    else if (cp < 0x800) { *o++ = (char)(0xC0 | (cp >> 6)); *o++ = (char)(0x80 | (cp & 63)); }
    else if (cp < 0x10000) { *o++ = (char)(0xE0 | (cp >> 12)); *o++ = (char)(0x80 | ((cp >> 6) & 63)); *o++ = (char)(0x80 | (cp & 63)); }
    else { *o++ = (char)(0xF0 | (cp >> 18)); *o++ = (char)(0x80 | ((cp >> 12) & 63)); *o++ = (char)(0x80 | ((cp >> 6) & 63)); *o++ = (char)(0x80 | (cp & 63)); }
    return o;
}

static const char *parse_str(P *p) {
    const char *s = p->p + 1, *q = s;
    while (q < p->end && *q != '"') { if (*q == '\\') q++; q++; }
    if (q >= p->end) { p->err = 1; return ""; }
    char *out = (char *)arena_alloc(p->a, (size_t)(q - s) + 1);
    if (!out) { p->err = 1; return ""; }
    char *o = out;
    for (const char *r = s; r < q;) {
        char c = *r++;
        if (c != '\\') { *o++ = c; continue; }
        c = *r++;
        switch (c) {
            case 'n': *o++ = '\n'; break;
            case 't': *o++ = '\t'; break;
            case 'r': *o++ = '\r'; break;
            case 'b': *o++ = '\b'; break;
            case 'f': *o++ = '\f'; break;
            case 'u': {
                int v = (r + 4 <= q) ? hex4(r) : -1;
                if (v < 0) { *o++ = '?'; break; }
                r += 4;
                unsigned cp = (unsigned)v;
                if (cp >= 0xD800 && cp < 0xDC00 && r + 6 <= q && r[0] == '\\' && r[1] == 'u') {
                    int lo = hex4(r + 2);
                    if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (unsigned)(lo - 0xDC00); r += 6; }
                }
                o = put_utf8(o, cp);
                break;
            }
            default: *o++ = c; break;
        }
    }
    *o = 0;
    p->p = q + 1;
    return out;
}

static void parse_val(P *p, JV *out) {
    memset(out, 0, sizeof *out);
    skipws(p);
    if (p->p >= p->end) { p->err = 1; return; }
    char c = *p->p;
    if (c == '{' || c == '[') {
        bool obj = (c == '{');
        char close = obj ? '}' : ']';
        p->p++;
        size_t base = p->sn;
        skipws(p);
        if (p->p < p->end && *p->p == close) {
            p->p++;
        } else {
            for (;;) {
                JV e;
                const char *key = NULL;
                if (obj) {
                    skipws(p);
                    if (p->p >= p->end || *p->p != '"') { p->err = 1; return; }
                    key = parse_str(p);
                    skipws(p);
                    if (p->p >= p->end || *p->p != ':') { p->err = 1; return; }
                    p->p++;
                }
                parse_val(p, &e);
                if (p->err) return;
                e.key = key;
                push(p, &e);
                if (p->err) return;
                skipws(p);
                if (p->p >= p->end) { p->err = 1; return; }
                if (*p->p == ',') { p->p++; continue; }
                if (*p->p == close) { p->p++; break; }
                p->err = 1; return;
            }
        }
        size_t n = p->sn - base;
        out->t = obj ? J_OBJ : J_ARR;
        out->n = (uint32_t)n;
        if (n) {
            out->u.items = (JV *)arena_alloc(p->a, n * sizeof(JV));
            if (!out->u.items) { p->err = 1; return; }
            memcpy(out->u.items, p->st + base, n * sizeof(JV));
        }
        p->sn = base;
    } else if (c == '"') {
        out->t = J_STR;
        out->u.s = parse_str(p);
    } else if (c == 't' && p->end - p->p >= 4) { out->t = J_TRUE; p->p += 4; }
    else if (c == 'f' && p->end - p->p >= 5) { out->t = J_FALSE; p->p += 5; }
    else if (c == 'n' && p->end - p->p >= 4) { out->t = J_NULL; p->p += 4; }
    else {
        char *e;
        double d = strtod(p->p, &e);
        if (e == p->p) { p->err = 1; return; }
        out->t = J_NUM; out->u.num = d; p->p = e;
    }
}

const JV *json_parse(Arena *a, const char *s, size_t len) {
    P p = { s, s + len, a, NULL, 0, 0, 0 };
    if (len >= 3 && (unsigned char)s[0] == 0xEF && (unsigned char)s[1] == 0xBB && (unsigned char)s[2] == 0xBF) p.p += 3;
    JV *root = (JV *)arena_alloc(a, sizeof(JV));
    if (!root) return NULL;
    parse_val(&p, root);
    free(p.st);
    return p.err ? NULL : root;
}

const JV *jget(const JV *o, const char *key) {
    if (!o || o->t != J_OBJ) return NULL;
    for (uint32_t i = 0; i < o->n; i++)
        if (o->u.items[i].key && strcmp(o->u.items[i].key, key) == 0) return &o->u.items[i];
    return NULL;
}
const JV *jat(const JV *a, int i) { return (a && a->t == J_ARR && i >= 0 && (uint32_t)i < a->n) ? &a->u.items[i] : NULL; }
int jlen(const JV *v) { return (v && (v->t == J_ARR || v->t == J_OBJ)) ? (int)v->n : 0; }
double jnum(const JV *v, double def) {
    if (!v) return def;
    if (v->t == J_NUM) return v->u.num;
    if (v->t == J_TRUE) return 1;
    if (v->t == J_FALSE) return 0;
    return def;
}
int jint(const JV *v, int def) { return (int)jnum(v, def); }
const char *jstr(const JV *v, const char *def) { return (v && v->t == J_STR) ? v->u.s : def; }
bool jbool(const JV *v, bool def) {
    if (!v) return def;
    if (v->t == J_TRUE) return true;
    if (v->t == J_FALSE || v->t == J_NULL) return false;
    if (v->t == J_NUM) return v->u.num != 0;
    return def;
}

/* ============================================================ textos */
typedef struct { uint32_t koff, voff; uint16_t klen; } Ent;
typedef struct { Ent *e; uint32_t mask; } Idx;
static char *tb; static size_t tlen;
static Idx ix_lines, ix_labels, ix_menus, ix_sys, ix_ui;
static char s_langname[40] = "English"; static bool s_es;      /* idioma del juego convertido (text.json) */

static size_t t_ws(size_t i) { while (i < tlen && (tb[i] == ' ' || tb[i] == '\n' || tb[i] == '\r' || tb[i] == '\t')) i++; return i; }
static size_t t_skipstr(size_t i) { i++; while (i < tlen && tb[i] != '"') { if (tb[i] == '\\') i++; i++; } return i + 1; }
static size_t t_skipval(size_t i) {
    i = t_ws(i);
    if (i >= tlen) return i;
    if (tb[i] == '"') return t_skipstr(i);
    if (tb[i] == '[' || tb[i] == '{') {
        int d = 0;
        do {
            char c = tb[i];
            if (c == '"') { i = t_skipstr(i); continue; }
            if (c == '[' || c == '{') d++;
            else if (c == ']' || c == '}') d--;
            i++;
        } while (d > 0 && i < tlen);
        return i;
    }
    while (i < tlen && tb[i] != ',' && tb[i] != '}' && tb[i] != ']') i++;
    return i;
}
static uint32_t fnv(const char *s, size_t n) { uint32_t h = 2166136261u; for (size_t i = 0; i < n; i++) { h ^= (unsigned char)s[i]; h *= 16777619u; } return h; }

static bool build_idx(const char *name, Idx *ix, uint32_t bits) {
    (void)bits;
    char pat[40];
    snprintf(pat, sizeof pat, "\"%s\":{", name);
    char *f = strstr(tb, pat);
    if (!f) return false;
    size_t start = (size_t)(f - tb) + strlen(pat);      /* despues de '{' */
    for (int pass = 0; pass < 2; pass++) {
        size_t i = start; uint32_t count = 0;
        for (;;) {
            i = t_ws(i);
            if (i >= tlen || tb[i] != '"') break;
            size_t ks = i + 1;
            i = t_skipstr(i);
            size_t kl = i - 1 - ks;
            i = t_ws(i);
            if (i >= tlen || tb[i] != ':') break;
            i = t_ws(i + 1);
            size_t vo = i;
            i = t_skipval(i);
            if (pass == 1) {
                uint32_t h = fnv(tb + ks, kl) & ix->mask;
                while (ix->e[h].voff) h = (h + 1) & ix->mask;
                ix->e[h].koff = (uint32_t)ks; ix->e[h].klen = (uint16_t)kl; ix->e[h].voff = (uint32_t)vo;
            }
            count++;
            i = t_ws(i);
            if (i < tlen && tb[i] == ',') i++;
        }
        if (pass == 0) {
            uint32_t cap = 16; while (cap < count * 2 + 2) cap <<= 1;
            ix->mask = cap - 1;
            ix->e = (Ent *)calloc(cap, sizeof(Ent));
            if (!ix->e) return false;
        }
    }
    return true;
}

static const Ent *find_ent(const Idx *ix, const char *id) {
    if (!ix->e) return NULL;
    size_t n = strlen(id);
    uint32_t h = fnv(id, n) & ix->mask;
    while (ix->e[h].voff) {
        if (ix->e[h].klen == n && memcmp(tb + ix->e[h].koff, id, n) == 0) return &ix->e[h];
        h = (h + 1) & ix->mask;
    }
    return NULL;
}

/* lee el string JSON que empieza en i; devuelve longitud escrita */
static int t_unesc(size_t i, char *dst, int cap) {
    int n = 0;
    i++;
    while (i < tlen && tb[i] != '"') {
        char c = tb[i++];
        char tmp[4]; int tl = 1; tmp[0] = c;
        if (c == '\\') {
            c = tb[i++];
            switch (c) {
                case 'n': tmp[0] = '\n'; break;
                case 't': tmp[0] = '\t'; break;
                case 'r': tmp[0] = '\r'; break;
                case 'u': {
                    int v = (i + 4 <= tlen) ? hex4(tb + i) : -1;
                    if (v < 0) { tmp[0] = '?'; break; }
                    i += 4;
                    unsigned cp = (unsigned)v;
                    if (cp >= 0xD800 && cp < 0xDC00 && i + 6 <= tlen && tb[i] == '\\' && tb[i + 1] == 'u') {
                        int lo = hex4(tb + i + 2);
                        if (lo >= 0xDC00 && lo < 0xE000) { cp = 0x10000 + ((cp - 0xD800) << 10) + (unsigned)(lo - 0xDC00); i += 6; }
                    }
                    char u8[5], *e = put_utf8(u8, cp);
                    tl = (int)(e - u8);
                    for (int k = 0; k < tl && k < 4; k++) tmp[k] = u8[k];
                    break;
                }
                default: tmp[0] = c; break;
            }
        }
        if (n + tl < cap) { memcpy(dst + n, tmp, (size_t)tl); n += tl; }
    }
    if (cap > 0) dst[n] = 0;
    return n;
}

bool text_load(const char *path) {
    size_t n = 0;
    char *b = read_file(path, &n);
    if (!b) return false;
    tb = b; tlen = n;
    build_idx("lines", &ix_lines, 15);
    build_idx("labels", &ix_labels, 11);
    build_idx("menus", &ix_menus, 7);
    build_idx("sysLabel", &ix_sys, 6);
    build_idx("uiTr", &ix_ui, 7);
    {   /* idioma del texto: "language":"Español" (null = original en ingles) */
        const char *p = strstr(tb, "\"language\":");
        if (p) {
            p += 11; while (*p == ' ') p++;
            if (*p == '"') { p++; size_t k = 0; while (*p && *p != '"' && k + 1 < sizeof s_langname) s_langname[k++] = *p++; if (k) { s_langname[k] = 0; } }
        }
        const char *l = s_langname;
        s_es = (tolower((unsigned char)l[0]) == 'e' && tolower((unsigned char)l[1]) == 's' && tolower((unsigned char)l[2]) == 'p') || !strncasecmp(l, "span", 4);
    }
    return ix_lines.e != NULL;
}

bool text_lines(const char *id, char *dst, int cap) {
    const Ent *e = find_ent(&ix_lines, id);
    if (!e || cap <= 1) return false;
    size_t i = e->voff;
    int len = 0;
    dst[0] = 0;
    if (tb[i] != '[') return false;
    i++;
    bool first = true;
    for (;;) {
        i = t_ws(i);
        if (i >= tlen || tb[i] == ']') break;
        if (tb[i] == '"') {
            if (!first && len + 1 < cap) { dst[len++] = '\n'; dst[len] = 0; }
            len += t_unesc(i, dst + len, cap - len);
            i = t_skipstr(i);
            first = false;
        } else i = t_skipval(i);
        i = t_ws(i);
        if (i < tlen && tb[i] == ',') i++;
    }
    return true;
}

static const char *str_val(const Idx *ix, const char *id) {
    static char ring[8][256];
    static int r;
    const Ent *e = find_ent(ix, id);
    if (!e || tb[e->voff] != '"') return NULL;
    char *d = ring[r++ & 7];
    t_unesc(e->voff, d, 256);
    return d;
}
const char *text_label(const char *id) { return str_val(&ix_labels, id); }
const char *text_menu(const char *key) {
    const char *s = str_val(&ix_menus, key);
    return s ? s : str_val(&ix_sys, key);
}

/* ============================================================ textos de la interfaz por idioma
   tr("English text|alternativa|otra") devuelve el texto de la interfaz en el IDIOMA DEL JUEGO:
     1) el que trae el propio juego/mod de idioma (text.json > uiTr, que convert_assets.py saca de los menus y etiquetas del juego,
        emparejando por el texto en ingles), probando cada alternativa;
     2) si el juego no lo trae y el idioma es español: la traduccion propia del motor (tabla de abajo);
     3) si no, el texto en ingles.
   Las alternativas ("Quit|Exit|Game End") son formas en que el juego original puede escribir lo mismo. */
typedef struct { const char *en, *es; } UiDef;
static const UiDef UIDEF[] = {
    { "New Game", "Juego nuevo" }, { "Continue", "Continuar" }, { "Options", "Opciones" }, { "Language", "Idioma" },
    { "Credits", "Créditos" }, { "Quit", "Salir" }, { "Items", "Objetos" }, { "Save", "Guardar" }, { "Load", "Cargar" },
    { "Controls", "Controles" }, { "Back", "Volver" }, { "Music Volume", "Volumen de música" }, { "Effects Volume", "Volumen de efectos" },
    { "Bottom Screen", "Pantalla de abajo" }, { "Performance", "Rendimiento" }, { "Menus and dialogs", "Menús y diálogos" },
    { "Game saved", "Partida guardada" }, { "Can't save here", "No se puede guardar aquí" }, { "Error saving", "Error al guardar" },
    { "Error loading", "Error al cargar" }, { "Which file do you want to load?", "¿Cuál archivo quieres cargar?" },
    { "Which file do you want to save to?", "¿En cuál archivo quieres guardar?" }, { "(no items)", "(sin objetos)" },
    { "File", "Archivo" }, { "Auto", "Auto" }, { "3DS port by", "Port a 3DS" }, { "Personal use. Do not distribute.", "Uso personal. No distribuir." },
    { "The Coffin of Andy and Leyley", "El ataúd de Andy y Leyley" },
    { "D-Pad / Circle Pad:  move and choose", "Cruceta / stick:  mover y elegir" }, { "A:  accept / talk / examine", "A:  aceptar / hablar / examinar" },
    { "B:  cancel / open menu", "B:  cancelar / abrir menú" }, { "X or START:  menu", "X o START:  menú" },
    { "Y or L (hold):  run", "Y o L (mantener):  correr" }, { "R (hold):  skip text", "R (mantener):  saltar texto" },
    { "A: accept / talk     B: cancel / menu", "A: aceptar / hablar     B: cancelar / menú" },
    { "Y or L (hold): run    R (hold): skip text", "Y o L (mantener): correr    R (mantener): saltar texto" },
    { "X or START: menu (items, save, load)", "X o START: menú (objetos, guardar, cargar)" },
    { "Personal 3DS port by SilverSkull777 - log: 3ds/coffin/log.txt", "Port personal de SilverSkull777 - registro: 3ds/coffin/log.txt" },
    { "Loading...", "Cargando..." }, { "3DS port by SilverSkull777", "Port 3DS por SilverSkull777" }, { "3D: on", "3D: activado" }, { "3D: raise the 3D slider", "3D: sube el control 3D" },
    { "Can't start the game", "No se puede iniciar el juego" }, { "Press START to exit", "Pulsa START para salir" },
    { "Missing sdmc:/3ds/coffin/data/System.json. Copy the coffin3ds_out folder there.", "Falta sdmc:/3ds/coffin/data/System.json. Copia la carpeta coffin3ds_out ahi." },
};
static void ui_norm(const char *s, size_t n, char *out, size_t cap) {      /* minusculas, solo letras y numeros ASCII */
    size_t k = 0;
    for (size_t i = 0; i < n && k + 1 < cap; i++) { unsigned char ch = (unsigned char)s[i]; if (isalnum(ch)) out[k++] = (char)tolower(ch); }
    out[k] = 0;
}
/* El log hace fflush en la SD en cada linea (decenas de ms). tr() se llama por primera vez justo cuando aparece un menu, asi que sus
   anotaciones se guardan en memoria y se escriben todas al cerrar el juego (ui_log_flush) para no producir tirones. */
static char s_uilog[6144]; static int s_uilen;
static void ui_note(const char *fmt, ...) {
    return; (void)fmt;      /* anotaciones de traduccion de menus: desactivadas */
    if (s_uilen >= (int)sizeof s_uilog - 200) return;
    va_list ap; va_start(ap, fmt);
    int n = vsnprintf(s_uilog + s_uilen, sizeof s_uilog - (size_t)s_uilen, fmt, ap);
    va_end(ap);
    if (n > 0) { s_uilen += n; if (s_uilen < (int)sizeof s_uilog - 1) s_uilog[s_uilen++] = '\n'; s_uilog[s_uilen] = 0; }
}
void ui_log_flush(void) {
    char *p = s_uilog;
    while (*p) { char *e = strchr(p, '\n'); if (e) *e = 0; logf_("%s", p); if (!e) break; p = e + 1; }
    s_uilen = 0; s_uilog[0] = 0;
}
const char *text_language(void) { return s_langname; }
/* Algunas entradas de los menus del juego guardan el NOMBRE de un idioma ("English", "Español"...) bajo una clave parecida a una
   palabra de la interfaz (en el log salio "Items" -> "English"). Un nombre de idioma nunca es una traduccion valida de un menu. */
static bool ui_is_lang_name(const char *v) {
    static const char *const L[] = { "english", "espanol", "spanish", "deutsch", "german", "francais", "french", "portugues", "portuguese",
        "italiano", "italian", "russian", "japanese", "korean", "chinese", "polski", "polish", "turkce", "turkish", "nederlands", "dutch", "svenska", "swedish" };
    char k[48]; ui_norm(v, strlen(v), k, sizeof k);
    for (size_t i = 0; i < sizeof L / sizeof L[0]; i++) if (!strcmp(k, L[i])) return true;
    return false;
}
const char *tr(const char *en) {
    static struct { const char *en; char out[112]; } cache[192];
    static int ncache;
    for (int i = 0; i < ncache; i++) if (cache[i].en == en) return cache[i].out;
    if (!tb) {      /* sin text.json (p. ej. error de arranque): el idioma de la consola */
        static int cl = -1;
        if (cl < 0) { u8 l = 1; if (R_SUCCEEDED(cfguInit())) { CFGU_GetSystemLanguage(&l); cfguExit(); } cl = (l == 4); }
        s_es = cl != 0;
    }
    char first[96] = ""; const char *res = NULL; const char *src = "ingles";
    const char *p = en; bool isfirst = true;
    while (*p) {
        size_t n = strcspn(p, "|");
        if (isfirst) { snprintf(first, sizeof first, "%.*s", (int)n, p); }
        char key[96]; ui_norm(p, n, key, sizeof key);
        if (key[0] && tb) {
            const char *v = str_val(&ix_ui, key);
            if (v && v[0] && ui_is_lang_name(v)) { ui_note("UI: descartado '%.*s' -> '%s' (es un nombre de idioma)", (int)n, p, v); v = NULL; }
            if (v && v[0]) { res = v; src = "juego"; break; }
        }
        p += n; if (*p == '|') p++;
        isfirst = false;
    }
    if (!res && s_es) for (size_t i = 0; i < sizeof UIDEF / sizeof UIDEF[0]; i++) if (!strcmp(UIDEF[i].en, first)) { res = UIDEF[i].es; src = "motor"; break; }
    if (!res) res = first;
    if (ncache >= (int)(sizeof cache / sizeof cache[0])) { static char tmp[112]; snprintf(tmp, sizeof tmp, "%s", res); return tmp; }
    cache[ncache].en = en; snprintf(cache[ncache].out, sizeof cache[ncache].out, "%s", res);
    if (tb) ui_note("UI: '%s' -> '%s' (%s)", first, cache[ncache].out, src);
    return cache[ncache++].out;
}

/* ============================================================ estado */
uint8_t g_sw[MAX_SW];
int g_var[MAX_VAR];
int g_items[MAX_ITEMS];
int g_party[8], g_party_n;
bool g_save_disabled, g_menu_disabled;
int g_refresh;
uint32_t g_frames;
uint32_t g_playframes;

#define SS_SIZE 16384
static uint32_t ss_key[SS_SIZE];
static uint8_t ss_val[SS_SIZE];
static uint32_t ss_mk(int map, int ev, int ch) { return ((uint32_t)(map & 0x7FFF) << 16) | ((uint32_t)(ev & 0xFFF) << 4) | (uint32_t)(ch & 15); }
static uint32_t ss_h(uint32_t k) { return (k * 2654435761u) >> 18; }   /* 14 bits */

bool ss_get(int map, int ev, int ch) {
    uint32_t k = ss_mk(map, ev, ch), h = ss_h(k) & (SS_SIZE - 1);
    while (ss_key[h]) { if (ss_key[h] == k) return ss_val[h]; h = (h + 1) & (SS_SIZE - 1); }
    return false;
}
void ss_set(int map, int ev, int ch, bool v) {
    uint32_t k = ss_mk(map, ev, ch), h = ss_h(k) & (SS_SIZE - 1);
    while (ss_key[h] && ss_key[h] != k) h = (h + 1) & (SS_SIZE - 1);
    if (ss_key[h] != k || ss_val[h] != (uint8_t)v) g_refresh = 1;
    ss_key[h] = k; ss_val[h] = v;
}

void state_reset(void) {
    actor_chars_reset();
    memset(g_sw, 0, sizeof g_sw);
    memset(g_var, 0, sizeof g_var);
    memset(g_items, 0, sizeof g_items);
    memset(ss_key, 0, sizeof ss_key);
    memset(ss_val, 0, sizeof ss_val);
    g_party_n = 0;
    g_save_disabled = g_menu_disabled = false;
    g_refresh = 1;
    g_playframes = 0;
    const JV *pm = jget(DB_SYSTEM, "partyMembers");
    for (int i = 0; i < jlen(pm) && i < 8; i++) g_party[g_party_n++] = jint(jat(pm, i), 0);
    extra_reset();
}

bool party_has(int actor) {
    for (int i = 0; i < g_party_n; i++) if (g_party[i] == actor) return true;
    return false;
}

/* ============================================================ base de datos */
Arena g_dbArena;
const JV *DB_SYSTEM, *DB_ACTORS, *DB_ITEMS, *DB_COMMON;

static const JV *load_db(const char *file) {
    char path[160];
    snprintf(path, sizeof path, ROOT "data/%s", file);
    size_t n = 0;
    char *b = read_file(path, &n);
    if (!b) { logf_("DB: falta %s", file); return NULL; }
    const JV *v = json_parse(&g_dbArena, b, n);
    free(b);
    if (!v) logf_("DB: error al leer %s", file);
    return v;
}

const JV *DB_WEAPONS, *DB_ARMORS, *DB_ANIMS, *DB_TILESETS;
/* datos que solo hacen falta a veces: se leen la primera vez que se piden (y si faltan, solo se intenta una vez) */
const JV *db_lazy(const JV **slot, const char *file) {
    static const JV **tried[8]; static int nt;
    if (*slot) return *slot;
    for (int i = 0; i < nt; i++) if (tried[i] == slot) return NULL;
    if (nt < 8) tried[nt++] = slot;
    *slot = load_db(file);
    return *slot;
}

bool db_load(void) {
    DB_SYSTEM = load_db("System.json");
    DB_ACTORS = load_db("Actors.json");
    DB_ITEMS = load_db("Items.json");
    DB_COMMON = load_db("CommonEvents.json");
    return DB_SYSTEM != NULL;
}

/* Cambiar imagen de personaje (comando 322 de MV): el grupo usa este sprite en vez del de la base de datos. Se guarda en la partida. */
static struct { bool set; char name[48]; int idx; } s_actImg[16];
void actor_set_char(int a, const char *name, int idx) {
    if (a <= 0 || a >= 16) return;
    s_actImg[a].set = true; snprintf(s_actImg[a].name, sizeof s_actImg[a].name, "%s", name ? name : ""); s_actImg[a].idx = idx; g_refresh = 1;
}
void actor_chars_reset(void) { memset(s_actImg, 0, sizeof s_actImg); }
const char *actor_char_name(int a) { if (a > 0 && a < 16 && s_actImg[a].set) return s_actImg[a].name; return jstr(jget(jat(DB_ACTORS, a), "characterName"), ""); }
int actor_char_index(int a) { if (a > 0 && a < 16 && s_actImg[a].set) return s_actImg[a].idx; return jint(jget(jat(DB_ACTORS, a), "characterIndex"), 0); }
/* Nombre del que habla (\\n<Shopkeeper>): se traduce con las tablas del juego (uiTr/labels/menus) y, si no estan, con unos pocos cargos comunes. */
const char *name_tr(const char *en) {
    static char ring[4][64]; static int r;
    if (!en || !en[0]) return en;
    const char *v = NULL;
    char key[96]; ui_norm(en, strlen(en), key, sizeof key);
    if (tb && key[0]) {
        v = str_val(&ix_ui, key);
        if (!v || !v[0]) { v = text_label(en); }
        if (!v || !v[0]) { v = text_label(key); }
        if (!v || !v[0]) { v = text_menu(en); }
    }
    if (v && (!v[0] || strlen(v) > 40 || strchr(v, '\n') || ui_is_lang_name(v))) v = NULL;
    if ((!v || !v[0]) && s_es) {
        static const char *const D[][2] = { { "lady", "Señora" }, { "shopkeeper", "Tendera" }, { "cashier", "Cajera" }, { "clerk", "Empleado" },
            { "customer", "Cliente" }, { "stranger", "Desconocido" }, { "cop", "Policía" }, { "officer", "Oficial" }, { "police", "Policía" } };
        for (size_t i = 0; i < sizeof D / sizeof D[0]; i++) if (!strcmp(key, D[i][0])) { v = D[i][1]; break; }
    }
    if (!v || !v[0] || !strcmp(v, en)) return en;
    char *d = ring[r++ & 3]; snprintf(d, 64, "%s", v);
    return d;
}
/* Un texto que en realidad es una referencia a un label: "(label)[ID]", "label ID", "label_ID", "label:ID" o solo "ID".
   Devuelve el texto traducido, o NULL si no es una referencia valida. */
const char *label_loose(const char *s) {
    if (!s || !s[0]) return NULL;
    char key[64]; const char *q = s;
    if (!strncmp(q, "(label)[", 8)) {
        q += 8; const char *e = strchr(q, ']');
        if (!e || e - q <= 0 || e - q >= (int)sizeof key) return NULL;
        memcpy(key, q, (size_t)(e - q)); key[e - q] = 0;
    } else {
        if (!strncmp(q, "label", 5) && (q[5] == ' ' || q[5] == '_' || q[5] == ':' || q[5] == '-' || q[5] == '.')) {
            q += 5; while (*q == ' ' || *q == '_' || *q == ':' || *q == '-' || *q == '.') q++;
        }
        size_t n = strlen(q);
        while (n > 0 && (q[n - 1] == ' ' || q[n - 1] == '\r' || q[n - 1] == '\n')) n--;
        if (n == 0 || n >= sizeof key) return NULL;
        memcpy(key, q, n); key[n] = 0;
    }
    return text_label(key);
}
const char *item_name(int id) {
    const char *n = jstr(jget(jat(DB_ITEMS, id), "name"), "");
    if (!n[0]) return n;
    const char *l = text_label(n);          /* el nombre es directamente la clave */
    if (!l) l = label_loose(n);             /* "label xxxx" / "(label)[xxxx]" */
    (void)l;
    return l ? l : n;
}

/* ============================================================ guardado */
typedef struct {
    char magic[4]; uint32_t version, playframes;
    int32_t map, x, y, dir;
    int32_t party_n, party[8];
    int32_t nss, nitems_pad;
} SaveHdr;

static void save_path(int slot, char *d, size_t n) { snprintf(d, n, ROOT "save%d.dat", slot); }

bool save_game(int slot) {
    devlog("GUARDAR: hueco %d (mapa %d, %d,%d)", slot, W.mapId, W.pl.x, W.pl.y);
    char p[160]; save_path(slot, p, sizeof p);
    FILE *f = fopen(p, "wb");
    if (!f) return false;
    SaveHdr h; memset(&h, 0, sizeof h);
    memcpy(h.magic, "TCS1", 4); h.version = 1; h.playframes = g_playframes;
    h.map = W.mapId; h.x = W.pl.x; h.y = W.pl.y; h.dir = W.pl.dir;
    h.party_n = g_party_n;
    for (int i = 0; i < 8; i++) h.party[i] = g_party[i];
    int nss = 0;
    for (int i = 0; i < SS_SIZE; i++) if (ss_key[i] && ss_val[i]) nss++;
    h.nss = nss; h.nitems_pad = W.pl.transparent;
    fwrite(&h, sizeof h, 1, f);
    fwrite(g_sw, 1, sizeof g_sw, f);
    fwrite(g_var, sizeof(int), MAX_VAR, f);
    fwrite(g_items, sizeof(int), MAX_ITEMS, f);
    for (int i = 0; i < SS_SIZE; i++)
        if (ss_key[i] && ss_val[i]) fwrite(&ss_key[i], 4, 1, f);
    {   /* imagenes de personaje cambiadas (comando 322): bloque opcional al final */
        int cnt = 0; for (int i = 1; i < 16; i++) if (s_actImg[i].set) cnt++;
        if (cnt) { fwrite("ACH1", 4, 1, f); fwrite(&cnt, 4, 1, f);
            for (int i = 1; i < 16; i++) if (s_actImg[i].set) { int32_t id = i, ix = s_actImg[i].idx; fwrite(&id, 4, 1, f); fwrite(&ix, 4, 1, f); fwrite(s_actImg[i].name, 1, 48, f); } }
    }
    g_savecount++;
    extra_save(f);      /* oro, temporizador, armas, nombres, musica... (bloque EXT2; las versiones viejas lo ignoran) */
    fclose(f);
    return true;
}

bool save_peek(int slot, int *map, uint32_t *pf, int *pn, int *party) {
    char p[160]; save_path(slot, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    SaveHdr h;
    bool ok = fread(&h, sizeof h, 1, f) == 1 && memcmp(h.magic, "TCS1", 4) == 0;
    fclose(f);
    if (ok) {
        if (map) *map = h.map;
        if (pf) *pf = h.playframes;
        if (pn) *pn = h.party_n < 0 ? 0 : h.party_n > 4 ? 4 : h.party_n;
        if (party) for (int i = 0; i < 4; i++) party[i] = h.party[i];
    }
    return ok;
}
bool save_exists(int slot, int *map, uint32_t *pf) { return save_peek(slot, map, pf, NULL, NULL); }

bool load_game(int slot) {
    devlog("CARGAR: hueco %d", slot);
    char p[160]; save_path(slot, p, sizeof p);
    FILE *f = fopen(p, "rb");
    if (!f) return false;
    SaveHdr h;
    if (fread(&h, sizeof h, 1, f) != 1 || memcmp(h.magic, "TCS1", 4) != 0) { fclose(f); return false; }
    state_reset();
    bool ok = fread(g_sw, 1, sizeof g_sw, f) == sizeof g_sw &&
              fread(g_var, sizeof(int), MAX_VAR, f) == MAX_VAR &&
              fread(g_items, sizeof(int), MAX_ITEMS, f) == MAX_ITEMS;
    for (int i = 0; ok && i < h.nss; i++) {
        uint32_t k;
        if (fread(&k, 4, 1, f) != 1) { ok = false; break; }
        uint32_t hh = ss_h(k) & (SS_SIZE - 1);
        while (ss_key[hh] && ss_key[hh] != k) hh = (hh + 1) & (SS_SIZE - 1);
        ss_key[hh] = k; ss_val[hh] = 1;
    }
    for (int blk = 0; ok && blk < 8; blk++) {       /* bloques opcionales (las partidas antiguas no los traen) */
        char mg[4]; int cnt = 0;
        if (fread(mg, 1, 4, f) != 4) break;
        if (!memcmp(mg, "ACH1", 4)) {               /* imagenes de personaje */
            if (fread(&cnt, 4, 1, f) != 1) break;
            for (int i = 0; i < cnt && i < 16; i++) { int32_t id, ix; char nm[48];
                if (fread(&id, 4, 1, f) != 1 || fread(&ix, 4, 1, f) != 1 || fread(nm, 1, 48, f) != 48) break;
                nm[47] = 0; actor_set_char(id, nm, ix); }
        } else if (!extra_load_block(f, mg)) break;
    }
    fclose(f);
    if (!ok) return false;
    g_party_n = h.party_n > 8 ? 8 : h.party_n;
    for (int i = 0; i < 8; i++) g_party[i] = h.party[i];
    g_playframes = h.playframes;
    { bool fh = W.folHide;
      world_set_start(h.map, h.x, h.y, h.dir);
      W.folHide = fh; }
    W.pl.transparent = h.nitems_pad != 0;
    extra_after_load();
    g_refresh = 1;
    return true;
}
