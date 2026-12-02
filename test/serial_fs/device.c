// A board's side of files over serial, on the host (doc/archive/serial_fs): the
// firmware's serial_fs_proto.c as it is, over stdin and stdout instead of the
// console UART, with a directory standing in for the board's storage. The
// test (test/serial_fs/run.rb) runs it under a pty and drives it with
// tools/fmrb_serial_fs.rb.
//
// Environment:
//   SERIAL_FS_ROOT   the directory that is "/" (required)
//   SERIAL_FS_NOISE  a seed: log lines are written between ours, and now and
//                    then a byte of a line of ours, or of what the PC sent,
//                    is spoiled -- what the PC must survive on a real line
//   SERIAL_FS_BAD    a speed that "does not work": once switched to it, what
//                    goes either way is spoiled until the speed is undone
//   SERIAL_FS_USB    set: a line without a speed (USB-Serial-JTAG): hello says
//                    baud=0 and a baud command is refused
//   SERIAL_FS_BAD_AFTER  ms: that speed works for this long, then goes bad
//                    (a line that fails in the middle of a session)

#include "serial_fs_proto.h"
#include "fmrb_hal_file.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/select.h>
#include <time.h>
#include <unistd.h>

static const char *s_root;
static unsigned s_noise;      /* 0: off */
static uint32_t s_bad;
static uint32_t s_baud = 115200;
static uint32_t s_bad_after;
static uint32_t s_baud_since;

static uint32_t now_ms(void);

static bool bad_now(void)
{
    return s_bad && s_baud == s_bad && now_ms() - s_baud_since >= s_bad_after;
}

static unsigned rnd(void)
{
    s_noise = s_noise * 1103515245u + 12345u;
    return (s_noise >> 16) & 0x7fff;
}

static uint32_t now_ms(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint32_t)(ts.tv_sec * 1000u + ts.tv_nsec / 1000000u);
}

/* ---- the port ---- */

void serial_fs_port_write(const char *s, size_t n)
{
    char buf[SERIAL_FS_OUT_MAX + 8];
    if (n > sizeof(buf)) n = sizeof(buf);
    memcpy(buf, s, n);
    if (bad_now()) {
        for (size_t i = 0; i + 1 < n; i += 3) buf[i] = (char)(0x80 | rnd());
    } else if (s_noise) {
        if (rnd() % 23 == 0) {
            const char *log = "I (12345) noise: a log line between the protocol's\n";
            fwrite(log, 1, strlen(log), stdout);
        }
        if (n > 8 && rnd() % 29 == 0) buf[rnd() % (n - 1)] ^= 0x04;
    }
    fwrite(buf, 1, n, stdout);
    fflush(stdout);
}

bool serial_fs_port_has_baud(void)
{
    return getenv("SERIAL_FS_USB") == NULL;
}

bool serial_fs_port_set_baud(uint32_t baud)
{
    s_baud = baud;
    s_baud_since = now_ms();
    return true;
}

size_t serial_fs_port_ident(char *out, size_t cap)
{
    int n = snprintf(out, cap, " board=narya_v3 host=fmruby-a1b2c3 mac=a1b2c3 fw=test line=%s",
                     getenv("SERIAL_FS_USB") ? "usb" : "uart");
    return n < 0 ? 0 : (size_t)n;
}

/* MD5 (RFC 1321), for the md5 command. */
typedef struct { uint32_t a, b, c, d; uint64_t len; uint8_t buf[64]; size_t used; } md5_t;

static uint32_t rol(uint32_t x, int c) { return (x << c) | (x >> (32 - c)); }

static void md5_block(md5_t *m, const uint8_t *p)
{
    static const uint32_t K[64] = {
        0xd76aa478, 0xe8c7b756, 0x242070db, 0xc1bdceee, 0xf57c0faf, 0x4787c62a, 0xa8304613, 0xfd469501,
        0x698098d8, 0x8b44f7af, 0xffff5bb1, 0x895cd7be, 0x6b901122, 0xfd987193, 0xa679438e, 0x49b40821,
        0xf61e2562, 0xc040b340, 0x265e5a51, 0xe9b6c7aa, 0xd62f105d, 0x02441453, 0xd8a1e681, 0xe7d3fbc8,
        0x21e1cde6, 0xc33707d6, 0xf4d50d87, 0x455a14ed, 0xa9e3e905, 0xfcefa3f8, 0x676f02d9, 0x8d2a4c8a,
        0xfffa3942, 0x8771f681, 0x6d9d6122, 0xfde5380c, 0xa4beea44, 0x4bdecfa9, 0xf6bb4b60, 0xbebfbc70,
        0x289b7ec6, 0xeaa127fa, 0xd4ef3085, 0x04881d05, 0xd9d4d039, 0xe6db99e5, 0x1fa27cf8, 0xc4ac5665,
        0xf4292244, 0x432aff97, 0xab9423a7, 0xfc93a039, 0x655b59c3, 0x8f0ccc92, 0xffeff47d, 0x85845dd1,
        0x6fa87e4f, 0xfe2ce6e0, 0xa3014314, 0x4e0811a1, 0xf7537e82, 0xbd3af235, 0x2ad7d2bb, 0xeb86d391,
    };
    static const int R[64] = {
        7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22, 7, 12, 17, 22,
        5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20, 5, 9, 14, 20,
        4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23, 4, 11, 16, 23,
        6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21, 6, 10, 15, 21,
    };
    uint32_t w[16];
    for (int i = 0; i < 16; i++) {
        w[i] = (uint32_t)p[i * 4] | ((uint32_t)p[i * 4 + 1] << 8) |
               ((uint32_t)p[i * 4 + 2] << 16) | ((uint32_t)p[i * 4 + 3] << 24);
    }
    uint32_t a = m->a, b = m->b, c = m->c, d = m->d;
    for (int i = 0; i < 64; i++) {
        uint32_t f;
        int g;
        if (i < 16) { f = (b & c) | (~b & d); g = i; }
        else if (i < 32) { f = (d & b) | (~d & c); g = (5 * i + 1) % 16; }
        else if (i < 48) { f = b ^ c ^ d; g = (3 * i + 5) % 16; }
        else { f = c ^ (b | ~d); g = (7 * i) % 16; }
        uint32_t t = d;
        d = c;
        c = b;
        b = b + rol(a + f + K[i] + w[g], R[i]);
        a = t;
    }
    m->a += a; m->b += b; m->c += c; m->d += d;
}

static void md5_update(md5_t *m, const uint8_t *p, size_t n)
{
    m->len += n;
    while (n > 0) {
        size_t k = 64 - m->used;
        if (k > n) k = n;
        memcpy(m->buf + m->used, p, k);
        m->used += k;
        p += k;
        n -= k;
        if (m->used == 64) { md5_block(m, m->buf); m->used = 0; }
    }
}

uint32_t serial_fs_port_md5(FILE *f, uint8_t *buf, size_t cap, uint8_t out[16])
{
    md5_t m = { 0x67452301, 0xefcdab89, 0x98badcfe, 0x10325476, 0, {0}, 0 };
    size_t n;
    while ((n = fread(buf, 1, cap, f)) > 0) md5_update(&m, buf, n);
    uint64_t bits = m.len * 8;
    uint32_t total = (uint32_t)m.len;
    uint8_t pad = 0x80;
    md5_update(&m, &pad, 1);
    pad = 0;
    while (m.used != 56) md5_update(&m, &pad, 1);
    uint8_t lb[8];
    for (int i = 0; i < 8; i++) lb[i] = (uint8_t)(bits >> (8 * i));
    md5_update(&m, lb, 8);
    uint32_t v[4] = { m.a, m.b, m.c, m.d };
    for (int i = 0; i < 16; i++) out[i] = (uint8_t)(v[i / 4] >> (8 * (i % 4)));
    return total;
}

/* ---- the file HAL's part ---- */

fmrb_err_t fmrb_hal_file_resolve_path(const char *virtual_path, char *out, size_t out_len)
{
    int n = snprintf(out, out_len, "%s%s", s_root, strcmp(virtual_path, "/") == 0 ? "" : virtual_path);
    return n < 0 || (size_t)n >= out_len ? FMRB_ERR_INVALID_PARAM : FMRB_OK;
}

bool fmrb_hal_file_change(const char *real_path, fmrb_file_change_t change)
{
    (void)real_path;
    (void)change;
    return false;
}

fmrb_err_t fmrb_hal_file_statfs(const char *path, uint64_t *total_bytes, uint64_t *free_bytes)
{
    (void)path;
    if (total_bytes) *total_bytes = 8u * 1024 * 1024;
    if (free_bytes) *free_bytes = 5u * 1024 * 1024;
    return FMRB_OK;
}

/* ---- the board ---- */

static serial_fs_t s_fs;

int main(void)
{
    s_root = getenv("SERIAL_FS_ROOT");
    if (!s_root) {
        fprintf(stderr, "SERIAL_FS_ROOT not set\n");
        return 2;
    }
    if (getenv("SERIAL_FS_NOISE")) s_noise = (unsigned)strtoul(getenv("SERIAL_FS_NOISE"), NULL, 10);
    if (getenv("SERIAL_FS_BAD")) s_bad = (uint32_t)strtoul(getenv("SERIAL_FS_BAD"), NULL, 10);
    if (getenv("SERIAL_FS_BAD_AFTER")) s_bad_after = (uint32_t)strtoul(getenv("SERIAL_FS_BAD_AFTER"), NULL, 10);
    /* The boot log a board prints before it listens. */
    fputs("I (310) boot: a board starting\nI (320) app_main: Family mruby OS initialization complete\n", stdout);
    fflush(stdout);

    /* Like app_main's poll: nothing but a hello starts a session. */
    char wake[128];
    size_t wl = 0;
    bool in_session = false;
    uint8_t rx[256];
    for (;;) {
        fd_set rd;
        FD_ZERO(&rd);
        FD_SET(0, &rd);
        struct timeval tv = { 0, 20000 };
        int r = select(1, &rd, NULL, NULL, &tv);
        ssize_t n = 0;
        if (r > 0) {
            n = read(0, rx, sizeof(rx));
            if (n <= 0) return 0;
            if (bad_now()) {
                for (ssize_t i = 0; i < n; i += 2) rx[i] ^= 0x20;
            } else if (s_noise && rnd() % 97 == 0) {
                rx[rnd() % (unsigned)n] ^= 0x01;
            }
        }
        if (!in_session) {
            for (ssize_t i = 0; i < n && !in_session; i++) {
                if (rx[i] == '\n') {
                    wake[wl] = '\0';
                    if (wl && wake[wl - 1] == '\r') wake[wl - 1] = '\0';
                    if (serial_fs_is_hello(wake)) {
                        in_session = true;
                        serial_fs_init(&s_fs, getenv("SERIAL_FS_USB") ? 0 : 115200, now_ms());
                        serial_fs_line(&s_fs, wake, now_ms());
                        /* The rest of this read belongs to the session. */
                        serial_fs_feed(&s_fs, rx + i + 1, (size_t)(n - i - 1), now_ms());
                    }
                    wl = 0;
                } else if (wl + 1 < sizeof(wake)) {
                    wake[wl++] = (char)rx[i];
                }
            }
        } else {
            if (n > 0) serial_fs_feed(&s_fs, rx, (size_t)n, now_ms());
            serial_fs_tick(&s_fs, now_ms());
            if (s_fs.end) {
                serial_fs_finish(&s_fs);
                bool reboot = s_fs.reboot;
                s_baud = 115200;
                in_session = false;
                wl = 0;
                if (reboot) {
                    fputs("I (310) boot: rebooted\n", stdout);
                    fflush(stdout);
                }
            }
        }
    }
}
