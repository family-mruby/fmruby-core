/*
 * display_partial_check.cpp - the partial present's check: the command file,
 * the counters and the panel dumps (display_partial_check.h). Everything here
 * runs on the display task and lives in PSRAM.
 */
#include "display_partial_check.h"

#include "fmrb_attr.h"
#include "fmrb_hal_file.h"
#include "fmrb_hal_time.h"
#include "fmrb_log.h"
#include "esp_cache.h"
#include "esp_heap_caps.h"

#include <cstdarg>
#include <cstdio>
#include <cstdlib>
#include <cstring>

static const char *TAG = "pp";
#define PP_CMD "/tmp/pp.cmd"
#define PP_OUT "/tmp/pp.out"
#define PP_SAMPLES 1024

struct pp_kind_t {
    uint32_t n, sum_px;
    uint32_t us[PP_SAMPLES], compose[PP_SAMPLES], out[PP_SAMPLES], px[PP_SAMPLES];
    uint32_t compared, bad, max_diff, max_off, sum_off;
};
FMRB_EXT_RAM_BSS_ATTR pp_ctl_t g_pp;
FMRB_EXT_RAM_BSS_ATTR static pp_kind_t s_k[2][PP_KINDS];   /* [partial on] */
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_switches;
FMRB_EXT_RAM_BSS_ATTR static bool s_was_on;
FMRB_EXT_RAM_BSS_ATTR static bool s_ready;
FMRB_EXT_RAM_BSS_ATTR static uint64_t s_next_poll;
FMRB_EXT_RAM_BSS_ATTR static int s_snap_after;      /* cursor moves still to go */
FMRB_EXT_RAM_BSS_ATTR static bool s_snap_now;
FMRB_EXT_RAM_BSS_ATTR static char s_snap_name[24];
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_snap[2];    /* panel, reference */
FMRB_EXT_RAM_BSS_ATTR static size_t s_snap_len, s_snap_pos;
FMRB_EXT_RAM_BSS_ATTR static FILE *s_snap_fp;
FMRB_EXT_RAM_BSS_ATTR static int s_snap_file;       /* 1, 2: being written */
FMRB_EXT_RAM_BSS_ATTR static uint32_t s_sorted[PP_SAMPLES];
FMRB_EXT_RAM_BSS_ATTR static uint8_t *s_ref;        /* the whole scale-out compared with */

void pp_printf(const char *fmt, ...)
{
    char line[200];
    va_list ap;
    va_start(ap, fmt);
    vsnprintf(line, sizeof(line), fmt, ap);
    va_end(ap);
    FMRB_LOGW(TAG, "%s", line);
    FILE *f = fopen(PP_OUT, "a");
    if (f) { fprintf(f, "%s\n", line); fclose(f); }
}

void pp_note(int kind, uint32_t us, uint32_t compose_us, uint32_t out_us, uint32_t pixels)
{
    pp_kind_t *k = &s_k[pp_partial_on()][kind];
    if (k->n < PP_SAMPLES) {
        k->us[k->n] = us; k->compose[k->n] = compose_us;
        k->out[k->n] = out_us; k->px[k->n] = pixels;
    }
    k->n++;
}

static void snap_take(void)
{
    partial_panel_t p;
    pp_own_panel(&p);
    const size_t len = p.bytes;
    for (int i = 0; i < 2; i++) {
        if (!s_snap[i]) s_snap[i] = (uint8_t *)heap_caps_malloc(len, MALLOC_CAP_SPIRAM);
    }
    if (!s_snap[0] || !s_snap[1] || !s_ref) { pp_printf("snap: no memory"); return; }
    memcpy(s_snap[0], p.fb, len);
    memcpy(s_snap[1], s_ref, len);
    s_snap_len = len;
    s_snap_file = 1;
    s_snap_pos = 0;
}

bool pp_wants_compare(int kind)
{
    /* Counted here, compared at the last one only. */
    const bool last = kind == PP_CURSOR && s_snap_after > 0 && --s_snap_after == 0;
    if (last) s_snap_now = true;
    return g_pp.check || last;
}

void pp_compared(int kind, const pp_compare_t *c)
{
    pp_kind_t *k = &s_k[pp_partial_on()][kind];
    k->compared++;
    if (c->diff) {
        k->bad++;
        if (k->bad <= 5) {
            pp_printf("diff on=%d kind=%d n=%lu off_cursor=%lu at %d,%d-%d,%d",
                      (int)pp_partial_on(), kind,
                      (unsigned long)c->diff, (unsigned long)c->diff_off_cursor,
                      c->x0, c->y0, c->x1, c->y1);
        }
    }
    if (c->diff > k->max_diff) k->max_diff = c->diff;
    if (c->diff_off_cursor > k->max_off) k->max_off = c->diff_off_cursor;
    k->sum_off += c->diff_off_cursor;
    if (s_snap_now) {
        s_snap_now = false;
        snap_take();
        pp_printf("snapc %s: diff=%lu off_cursor=%lu", s_snap_name,
                  (unsigned long)c->diff, (unsigned long)c->diff_off_cursor);
    }
}

static int cmp_u32(const void *a, const void *b)
{
    uint32_t x = *(const uint32_t *)a, y = *(const uint32_t *)b;
    return (x > y) - (x < y);
}

static uint32_t median(const uint32_t *v, uint32_t n, uint32_t *max)
{
    memcpy(s_sorted, v, n * sizeof(uint32_t));
    qsort(s_sorted, n, sizeof(uint32_t), cmp_u32);
    *max = s_sorted[n - 1];
    return s_sorted[(n - 1) / 2];
}

static void stat_print(void)
{
    static const char *const names[PP_KINDS] = {"cursor", "partial", "full", "commit"};
    pp_printf("stat on=%d mode=%d check=%d switches=%lu", (int)pp_partial_on(),
              g_pp.mode, (int)g_pp.check, (unsigned long)s_switches);
    s_switches = 0;
    for (int b = 1; b >= 0; b--) for (int i = 0; i < PP_KINDS; i++) {
        pp_kind_t *k = &s_k[b][i];
        uint32_t n = k->n < PP_SAMPLES ? k->n : PP_SAMPLES;
        if (!n) continue;
        uint32_t mt, mc, mo, mp;
        uint32_t t = median(k->us, n, &mt), c = median(k->compose, n, &mc);
        uint32_t o = median(k->out, n, &mo), p = median(k->px, n, &mp);
        pp_printf("%s %s n=%lu us med/max total=%lu/%lu compose=%lu/%lu out=%lu/%lu px=%lu/%lu"
                  " | compared=%lu bad=%lu max_diff=%lu max_off_cursor=%lu",
                  b ? "on " : "off", names[i], (unsigned long)k->n, (unsigned long)t, (unsigned long)mt,
                  (unsigned long)c, (unsigned long)mc, (unsigned long)o, (unsigned long)mo,
                  (unsigned long)p, (unsigned long)mp, (unsigned long)k->compared,
                  (unsigned long)k->bad, (unsigned long)k->max_diff, (unsigned long)k->max_off);
    }
    /* The partial frames one by one (pixels:us), so a clock tick can be told
     * from a keystroke. */
    char line[180];
    int len = 0;
    const pp_kind_t *k = &s_k[1][PP_PARTIAL];
    for (uint32_t i = 0; i < k->n && i < 60; i++) {
        len += snprintf(line + len, sizeof(line) - len, " %lu:%lu",
                        (unsigned long)k->px[i], (unsigned long)k->us[i]);
        if (len > 150) { pp_printf("p%s", line); len = 0; }
    }
    if (len) pp_printf("p%s", line);
    memset(s_k, 0, sizeof(s_k));
}

/* One piece of a dump per pass, so the commands keep flowing. */
static void snap_write(void)
{
    if (!s_snap_file) return;
    if (!s_snap_fp) {
        char path[48];
        snprintf(path, sizeof(path), "/mnt/sd/%s.%s", s_snap_name, s_snap_file == 1 ? "pan" : "ref");
        char real[64];
        fmrb_hal_file_resolve_path(path, real, sizeof(real));   /* the card's own mount */
        s_snap_fp = fopen(real, "wb");
        if (!s_snap_fp) { pp_printf("snap: cannot open %s", path); s_snap_file = 0; return; }
    }
    size_t left = s_snap_len - s_snap_pos;
    size_t n = left < 65536 ? left : 65536;
    if (fwrite(s_snap[s_snap_file - 1] + s_snap_pos, 1, n, s_snap_fp) != n) {
        pp_printf("snap: short write");
        s_snap_pos = s_snap_len;
    } else {
        s_snap_pos += n;
    }
    if (s_snap_pos >= s_snap_len) {
        fclose(s_snap_fp);
        s_snap_fp = nullptr;
        s_snap_pos = 0;
        if (++s_snap_file > 2) { s_snap_file = 0; pp_printf("snap %s written", s_snap_name); }
    }
}

/* ---------------------------------------------------- against the whole frame */

static uint8_t *psram_dma(size_t bytes)
{
    return (uint8_t *)heap_caps_aligned_alloc(128, bytes, MALLOC_CAP_SPIRAM);
}

/* A whole scale-out into q->fb, black around it, as present() leaves it. */
static bool whole_out(const partial_panel_t *q, ppa_client_handle_t srm, const void *fb, int fb_w, int fb_h)
{
    memset(q->fb, 0, q->bytes);
    esp_cache_msync(q->fb, q->bytes, ESP_CACHE_MSYNC_FLAG_DIR_C2M);
    return partial_ppa_scale(q, srm, fb, fb_w, fb_h, 0, 0, fb_w, fb_h);
}

/* Pixels of p that differ from the same shaped ref; the ones outside `skip`
 * (may be null) also apart. */
static void compare_panels(const partial_panel_t *p, const uint8_t *ref,
                           const partial_rect_t *skip, pp_compare_t *out)
{
    /* What is in memory is what the panel scans. */
    esp_cache_msync((void *)ref, p->bytes, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
    esp_cache_msync(p->fb, p->bytes, ESP_CACHE_MSYNC_FLAG_DIR_M2C);
    out->diff = out->diff_off_cursor = 0;
    out->x0 = p->w; out->y0 = p->h; out->x1 = out->y1 = 0;
    const size_t row = (size_t)p->w * p->bpp;
    for (int y = 0; y < p->h; y++) {
        const uint8_t *a = (const uint8_t *)p->fb + y * row;
        const uint8_t *b = ref + y * row;
        if (memcmp(a, b, row) == 0) continue;
        for (int x = 0; x < p->w; x++, a += p->bpp, b += p->bpp) {
            if (memcmp(a, b, p->bpp) == 0) continue;
            out->diff++;
            if (!skip || x < skip->x || x >= skip->x + skip->w ||
                y < skip->y || y >= skip->y + skip->h) out->diff_off_cursor++;
            if (x < out->x0) out->x0 = x;
            if (y < out->y0) out->y0 = y;
            if (x >= out->x1) out->x1 = x + 1;
            if (y >= out->y1) out->y1 = y + 1;
        }
    }
}

void pp_ppa_compare(void *fb, int fb_w, int fb_h,
                    int cx, int cy, int cw, int ch, pp_compare_t *out)
{
    memset(out, 0, sizeof(*out));
    out->diff = UINT32_MAX;
    partial_panel_t p;
    ppa_client_handle_t srm = pp_own_panel(&p);
    if (!srm || !p.fb) return;
    if (!s_ref) s_ref = psram_dma(p.bytes);
    if (!s_ref) return;
    partial_panel_t r = p;
    r.fb = s_ref;
    if (!whole_out(&r, srm, fb, fb_w, fb_h)) return;
    /* The cursor and the pixels its blending reaches. */
    const partial_rect_t k = partial_ppa_map(&p, fb_w, fb_h, cx - 1, cy - 1, cw + 2, ch + 2);
    compare_panels(&p, s_ref, cw > 0 ? &k : nullptr, out);
}

/* Median and maximum of n runs of one way, microseconds. */
static void time_put(const partial_panel_t *p, ppa_client_handle_t srm, const void *fb, int fb_w, int fb_h,
                     const int *r, partial_way_t way, uint32_t *med, uint32_t *max)
{
    uint32_t v[11];
    for (int n = 0; n < 11; n++) {
        const uint64_t t0 = fmrb_hal_time_get_us();
        partial_ppa_put(p, srm, fb, fb_w, fb_h, r[0], r[1], r[2], r[3], way);
        v[n] = (uint32_t)(fmrb_hal_time_get_us() - t0);
    }
    qsort(v, 11, sizeof(v[0]), cmp_u32);
    *med = v[5];
    *max = v[10];
}

/* The rim put_direct leaves wrong goes with the whole frame the caller asks
 * for afterwards. */
void pp_ppa_bench(void *fb, int fb_w, int fb_h)
{
    partial_panel_t p;
    ppa_client_handle_t srm = pp_own_panel(&p);
    if (!srm || !p.fb) return;
    const int rc[][4] = {{100, 100, 16, 16}, {100, 100, 84, 8}, {50, 60, 240, 13}, {0, 0, fb_w, 19},
                         {80, 20, 160, 120}, {33, 17, 240, 200}, {0, 0, fb_w, fb_h}};
    for (auto &r : rc) {
        uint32_t med[4], max[4];
        for (int w = PARTIAL_DIRECT; w <= PARTIAL_MENDED; w++) {
            time_put(&p, srm, fb, fb_w, fb_h, r, (partial_way_t)w, &med[w], &max[w]);
        }
        pp_printf("bench fb%d %dx%d med/max direct=%lu/%lu exact=%lu/%lu mended=%lu/%lu", fb_w, r[2], r[3],
                  (unsigned long)med[1], (unsigned long)max[1], (unsigned long)med[2],
                  (unsigned long)max[2], (unsigned long)med[3], (unsigned long)max[3]);
    }
}

/* Random pixels change in one rectangle after another; the panel aside, kept
 * up to date by partial_ppa_put only, has to stay what a whole scale-out of
 * the same frame gives. */
static void shape_size(const partial_panel_t *p, uint8_t *ref, ppa_client_handle_t srm,
                       uint16_t *fb, int fb_w, int fb_h)
{
    uint32_t rnd = 2463534242u;
    auto fill = [&](int x, int y, int w, int h) {
        for (int j = y; j < y + h; j++) for (int i = x; i < x + w; i++) {
            rnd ^= rnd << 13; rnd ^= rnd >> 17; rnd ^= rnd << 5;
            fb[j * fb_w + i] = (uint16_t)rnd;
        }
    };
    fill(0, 0, fb_w, fb_h);
    if (!whole_out(p, srm, fb, fb_w, fb_h)) { pp_printf("shape: scale-out failed"); return; }
    partial_panel_t r = *p;
    r.fb = ref;
    const int W = fb_w, H = fb_h;
    const int rc[][4] = {{0, 0, 16, 16}, {W - 16, 0, 16, 16}, {0, H - 16, 16, 16}, {W - 16, H - 16, 16, 16},
                         {0, 100, 9, 31}, {W - 7, 50, 7, 60}, {W / 2, 0, 33, 5}, {101, H - 3, 50, 3},
                         {17, 33, 85, 9}, {101, 57, 240, 13}, {3, 5, 201, 111}, {33, 17, 240, 200},
                         {1, 1, 1, 1}, {0, 40, W, 60}, {0, 0, W, H}};
    uint32_t bad = 0;
    for (auto &q : rc) {
        fill(q[0], q[1], q[2], q[3]);
        const bool ok = partial_ppa_put(p, srm, fb, W, H, q[0], q[1], q[2], q[3], (partial_way_t)g_pp.mode);
        pp_compare_t c = {};
        if (!ok || !whole_out(&r, srm, fb, W, H)) { pp_printf("shape: put failed"); bad++; continue; }
        compare_panels(p, ref, nullptr, &c);
        uint32_t med, max;
        time_put(p, srm, fb, W, H, q, (partial_way_t)g_pp.mode, &med, &max);
        pp_printf("shape fb%d bpp%d rot%d %d,%d %dx%d diff=%lu med=%lu max=%lu", W, p->bpp, (int)p->rot90,
                  q[0], q[1], q[2], q[3], (unsigned long)c.diff, (unsigned long)med, (unsigned long)max);
        if (c.diff) bad++;
    }
    pp_printf("shape fb%d bpp%d rot%d: %d rectangles, %lu bad", W, p->bpp, (int)p->rot90,
              (int)(sizeof(rc) / sizeof(rc[0])), (unsigned long)bad);
}

static void shape_check(bool tab5)
{
    partial_panel_t own, p = {};
    ppa_client_handle_t srm = pp_own_panel(&own);
    p.w = tab5 ? 720 : 1280;
    p.h = tab5 ? 1280 : 720;
    p.bpp = tab5 ? 2 : 3;
    p.rot90 = tab5;
    p.bytes = (size_t)p.w * p.h * p.bpp;
    p.fb = psram_dma(p.bytes);
    uint8_t *ref = psram_dma(p.bytes);
    uint16_t *fb = (uint16_t *)psram_dma(640 * 360 * 2);
    if (srm && p.fb && ref && fb) {
        shape_size(&p, ref, srm, fb, 640, 360);
        shape_size(&p, ref, srm, fb, 426, 240);
    } else {
        pp_printf("shape: no memory");
    }
    heap_caps_free(p.fb);
    heap_caps_free(ref);
    heap_caps_free(fb);
    pp_printf("shape done");
}

void pp_poll(void)
{
    if (pp_partial_on() != s_was_on) { s_was_on = !s_was_on; s_switches++; }
    if (!s_ready) { s_ready = true; g_pp.mode = 2; g_pp.check = false; }
    snap_write();
    const uint64_t now = fmrb_hal_time_get_us();
    if (now < s_next_poll) return;
    s_next_poll = now + 150000;
    FILE *f = fopen(PP_CMD, "r");
    if (!f) return;
    char buf[256];
    size_t len = fread(buf, 1, sizeof(buf) - 1, f);
    fclose(f);
    remove(PP_CMD);
    buf[len] = 0;
    char *save = nullptr;
    for (char *l = strtok_r(buf, "\n", &save); l; l = strtok_r(nullptr, "\n", &save)) {
        int n = 0;
        if (sscanf(l, "mode %d", &n) == 1) {
            pp_partial_set(n != 0);
            if (n) g_pp.mode = n;
            pp_present_now();   /* nothing of the last mode stays on the panel */
            pp_printf("mode %d", n);
        }
        else if (sscanf(l, "check %d", &n) == 1) { g_pp.check = n != 0; pp_printf("check %d", n); }
        else if (strcmp(l, "stat") == 0) stat_print();
        else if (strcmp(l, "bench") == 0) { pp_bench_now(); pp_printf("bench done"); }
        else if (sscanf(l, "shape %d", &n) == 1) shape_check(n != 0);
        else if (sscanf(l, "snapc %d %23s", &n, s_snap_name) == 2) s_snap_after = n;
        else if (sscanf(l, "snap %23s", s_snap_name) == 1) {
            pp_compare_t c;
            pp_compare_now(&c);
            snap_take();
            pp_printf("snap %s: diff=%lu off_cursor=%lu", s_snap_name,
                      (unsigned long)c.diff, (unsigned long)c.diff_off_cursor);
        }
    }
}
