// Files over the serial console: the line protocol (doc/archive/serial_fs/plan.md).
// The port (serial_fs_esp32.c on the boards, test/serial_fs/ on the host)
// hands it bytes and gives it a way to write a line; everything else is here.
//
// Stack: every buffer lives in serial_fs_t (PSRAM on the board); a handler
// keeps a few scalars and one stat on its frame, and formats with
// fmrb_snprintf, so the session task's stack is mostly libc's file calls.

#include "serial_fs_proto.h"

#include "fmrb_hal_file.h"
#include "fmrb_printf.h"

#include <dirent.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

#define MAX_TOKENS 8

/* ---- CRC-32 (zlib's), base64, %-encoding ---- */

static const uint32_t s_crc_nibble[16] = {
    0x00000000u, 0x1db71064u, 0x3b6e20c8u, 0x26d930acu,
    0x76dc4190u, 0x6b6b51f4u, 0x4db26158u, 0x5005713cu,
    0xedb88320u, 0xf00f9344u, 0xd6d6a3e8u, 0xcb61b38cu,
    0x9b64c2b0u, 0x86d3d2d4u, 0xa00ae278u, 0xbdbdf21cu,
};

uint32_t serial_fs_crc32(uint32_t crc, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    crc = ~crc;
    for (size_t i = 0; i < n; i++) {
        crc ^= p[i];
        crc = (crc >> 4) ^ s_crc_nibble[crc & 15];
        crc = (crc >> 4) ^ s_crc_nibble[crc & 15];
    }
    return ~crc;
}

static const char s_b64[] = "ABCDEFGHIJKLMNOPQRSTUVWXYZabcdefghijklmnopqrstuvwxyz0123456789+/";

static size_t b64_encode(const uint8_t *in, size_t n, char *out)
{
    size_t o = 0;
    size_t i = 0;
    for (; i + 2 < n; i += 3) {
        uint32_t v = ((uint32_t)in[i] << 16) | ((uint32_t)in[i + 1] << 8) | in[i + 2];
        out[o++] = s_b64[(v >> 18) & 63];
        out[o++] = s_b64[(v >> 12) & 63];
        out[o++] = s_b64[(v >> 6) & 63];
        out[o++] = s_b64[v & 63];
    }
    if (i < n) {
        uint32_t v = (uint32_t)in[i] << 16;
        if (i + 1 < n) v |= (uint32_t)in[i + 1] << 8;
        out[o++] = s_b64[(v >> 18) & 63];
        out[o++] = s_b64[(v >> 12) & 63];
        out[o++] = i + 1 < n ? s_b64[(v >> 6) & 63] : '=';
        out[o++] = '=';
    }
    return o;
}

static int b64_value(char c)
{
    if (c >= 'A' && c <= 'Z') return c - 'A';
    if (c >= 'a' && c <= 'z') return c - 'a' + 26;
    if (c >= '0' && c <= '9') return c - '0' + 52;
    if (c == '+') return 62;
    if (c == '/') return 63;
    return -1;
}

/* Decode into out (cap bytes). Returns the byte count, or -1 for text that is
 * not base64 or would not fit. */
static long b64_decode(const char *in, size_t n, uint8_t *out, size_t cap)
{
    if (n % 4 != 0) return -1;
    size_t o = 0;
    for (size_t i = 0; i < n; i += 4) {
        int a = b64_value(in[i]);
        int b = b64_value(in[i + 1]);
        int c = in[i + 2] == '=' ? 0 : b64_value(in[i + 2]);
        int d = in[i + 3] == '=' ? 0 : b64_value(in[i + 3]);
        if (a < 0 || b < 0 || c < 0 || d < 0) return -1;
        if (in[i + 2] == '=' && in[i + 3] != '=') return -1;
        if ((in[i + 2] == '=' || in[i + 3] == '=') && i + 4 != n) return -1;
        uint32_t v = ((uint32_t)a << 18) | ((uint32_t)b << 12) | ((uint32_t)c << 6) | (uint32_t)d;
        size_t k = in[i + 2] == '=' ? 1 : in[i + 3] == '=' ? 2 : 3;
        if (o + k > cap) return -1;
        out[o++] = (uint8_t)(v >> 16);
        if (k > 1) out[o++] = (uint8_t)(v >> 8);
        if (k > 2) out[o++] = (uint8_t)v;
    }
    return (long)o;
}

static int hex_value(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

/* %XX decoding of a path token. False for a bad escape, a NUL or no room. */
static bool pct_decode(const char *in, char *out, size_t cap)
{
    size_t o = 0;
    for (; *in; in++) {
        int c = (unsigned char)*in;
        if (c == '%') {
            int h = hex_value(in[1]);
            int l = h < 0 ? -1 : hex_value(in[2]);
            if (l < 0) return false;
            c = h * 16 + l;
            if (c == 0) return false;
            in += 2;
        }
        if (o + 1 >= cap) return false;
        out[o++] = (char)c;
    }
    out[o] = '\0';
    return true;
}

/* ---- lines ---- */

/* A command or status line ends in " #" and eight hex digits, the CRC-32 of
 * what comes before them. Returns the length of that part, or 0. */
static size_t checked_len(const char *line)
{
    size_t n = strlen(line);
    if (n < 11 || line[n - 10] != ' ' || line[n - 9] != '#') return 0;
    uint32_t want = 0;
    for (size_t i = n - 8; i < n; i++) {
        int v = hex_value(line[i]);
        if (v < 0) return 0;
        want = (want << 4) | (uint32_t)v;
    }
    size_t body = n - 10;
    return serial_fs_crc32(0, line, body) == want ? body : 0;
}

bool serial_fs_is_hello(const char *line)
{
    size_t body = checked_len(line);
    if (body == 0 || strncmp(line, "@fs ", 4) != 0) return false;
    const char *p = line + 4;
    while (*p >= '0' && *p <= '9') p++;
    return p > line + 4 && strncmp(p, " hello", 6) == 0 &&
           (p + 6 == line + body || p[6] == ' ');
}

/* Write "@FS <seq> <text> #<crc>\n". */
static void reply(serial_fs_t *s, uint32_t seq, const char *fmt, ...)
{
    int n = fmrb_snprintf(s->out, sizeof(s->out), "@FS %lu ", (unsigned long)seq);
    va_list ap;
    va_start(ap, fmt);
    int m = fmrb_vsnprintf(s->out + n, sizeof(s->out) - (size_t)n - 12, fmt, ap);
    va_end(ap);
    if (m < 0) m = 0;
    size_t len = (size_t)n + (size_t)m;
    if (len > sizeof(s->out) - 12) len = sizeof(s->out) - 12;
    uint32_t crc = serial_fs_crc32(0, s->out, len);
    len += (size_t)fmrb_snprintf(s->out + len, sizeof(s->out) - len, " #%08lx\n", (unsigned long)crc);
    serial_fs_port_write(s->out, len);
}

/* ---- the payload of an answer: data lines, then the status line ---- */

static void pay_begin(serial_fs_t *s, uint32_t seq)
{
    s->seq = seq;
    s->io_len = 0;
    s->pay_crc = 0;
    s->pay_len = 0;
}

static void pay_flush(serial_fs_t *s)
{
    if (s->io_len == 0) return;
    int n = fmrb_snprintf(s->out, sizeof(s->out), "@FD %lu ", (unsigned long)s->seq);
    size_t len = (size_t)n + b64_encode(s->io, s->io_len, s->out + n);
    s->out[len++] = '\n';
    serial_fs_port_write(s->out, len);
    s->pay_crc = serial_fs_crc32(s->pay_crc, s->io, s->io_len);
    s->pay_len += (uint32_t)s->io_len;
    s->io_len = 0;
}

static void pay_add(serial_fs_t *s, const void *data, size_t n)
{
    const uint8_t *p = (const uint8_t *)data;
    while (n > 0) {
        size_t k = sizeof(s->io) - s->io_len;
        if (k > n) k = n;
        memcpy(s->io + s->io_len, p, k);
        s->io_len += k;
        p += k;
        n -= k;
        if (s->io_len == sizeof(s->io)) pay_flush(s);
    }
}

/* A name %-encoded (space, controls, '%', DEL and every non-ASCII byte), so
 * it never splits a row or its fields. */
static void pay_name(serial_fs_t *s, const char *name)
{
    static const char hex[] = "0123456789ABCDEF";
    for (const unsigned char *p = (const unsigned char *)name; *p; p++) {
        if (*p <= 0x20 || *p == '%' || *p >= 0x7f) {
            char e[3] = { '%', hex[*p >> 4], hex[*p & 15] };
            pay_add(s, e, 3);
        } else {
            pay_add(s, p, 1);
        }
    }
}

/* ---- paths ---- */

/* A path token -> s->vpath (decoded, absolute, no ".." segment) and s->rpath
 * (where it is on this machine). Serial reaches every file: no root list and
 * no secret classes, unlike the WiFi and BLE paths. */
static bool take_path(serial_fs_t *s, const char *tok)
{
    if (!tok || !pct_decode(tok, s->vpath, sizeof(s->vpath)) || s->vpath[0] != '/') return false;
    for (const char *p = s->vpath; *p; p++) {
        if (p[0] == '.' && p[1] == '.' && (p[2] == '\0' || p[2] == '/') &&
            (p == s->vpath || p[-1] == '/')) {
            return false;
        }
    }
    return fmrb_hal_file_resolve_path(s->vpath, s->rpath, sizeof(s->rpath)) == FMRB_OK;
}

static bool take_u32(const char *tok, uint32_t *out)
{
    if (!tok || !*tok) return false;
    uint32_t v = 0;
    for (const char *p = tok; *p; p++) {
        if (*p < '0' || *p > '9') return false;
        uint32_t d = (uint32_t)(*p - '0');
        if (v > (UINT32_MAX - d) / 10) return false;
        v = v * 10 + d;
    }
    *out = v;
    return true;
}

static bool take_hex32(const char *tok, uint32_t *out)
{
    if (!tok || strlen(tok) != 8) return false;
    uint32_t v = 0;
    for (const char *p = tok; *p; p++) {
        int h = hex_value(*p);
        if (h < 0) return false;
        v = (v << 4) | (uint32_t)h;
    }
    *out = v;
    return true;
}

/* ---- the commands ---- */

static void cmd_hello(serial_fs_t *s, uint32_t seq)
{
    char ident[96];
    serial_fs_port_ident(ident, sizeof(ident));
    /* The write chunk the PC should send: on a line without a speed (USB)
     * the data comes faster than the board may read it while busy, and
     * that driver drops what does not fit its receive ring, so a chunk has
     * to fit there (base64 makes 2 KB about 2.8 KB). */
    reply(s, seq, "OK hello v=%d%s baud=%lu chunk=%d read=%d", SERIAL_FS_VERSION, ident,
          (unsigned long)s->baud, s->baud == 0 ? SERIAL_FS_CHUNK_USB : SERIAL_FS_CHUNK_MAX,
          SERIAL_FS_READ_MAX);
}

static void cmd_baud(serial_fs_t *s, uint32_t seq, const char *arg, uint32_t now_ms)
{
    static const uint32_t ok[] = { 115200, 230400, 460800, 921600, 1500000, 2000000 };
    uint32_t b = 0;
    bool known = false;
    if (take_u32(arg, &b)) {
        for (size_t i = 0; i < sizeof(ok) / sizeof(ok[0]); i++) known |= ok[i] == b;
    }
    if (!known) {
        reply(s, seq, "ERR arg baud");
        return;
    }
    if (!serial_fs_port_has_baud()) {
        reply(s, seq, "ERR unsupported (this line has no speed)");
        return;
    }
    reply(s, seq, "OK baud %lu", (unsigned long)b);
    if (b == s->baud) return;
    uint32_t old = s->baud;
    if (!serial_fs_port_set_baud(b)) return;
    /* Kept only when a good command comes at the new speed before the
     * deadline; otherwise both sides fall back (the PC by its own clock). */
    if (s->baud_deadline == 0) s->baud_old = old;
    s->baud = b;
    s->baud_deadline = now_ms + SERIAL_FS_BAUD_TRY_MS;
    if (s->baud_deadline == 0) s->baud_deadline = 1;
}

static void cmd_list(serial_fs_t *s, uint32_t seq, const char *arg)
{
    if (!take_path(s, arg)) { reply(s, seq, "ERR arg path"); return; }
    DIR *dir = opendir(s->rpath);
    if (!dir) { reply(s, seq, "ERR noent"); return; }
    pay_begin(s, seq);
    size_t base = strlen(s->rpath);
    struct dirent *ent;
    struct stat st;
    uint32_t count = 0;
    while ((ent = readdir(dir)) != NULL) {
        if (strcmp(ent->d_name, ".") == 0 || strcmp(ent->d_name, "..") == 0) continue;
        bool is_dir = ent->d_type == DT_DIR;
        unsigned long size = 0;
        if (base + 1 + strlen(ent->d_name) < sizeof(s->rpath)) {
            s->rpath[base] = '/';
            strcpy(s->rpath + base + 1, ent->d_name);
            if (stat(s->rpath, &st) == 0) {
                is_dir = S_ISDIR(st.st_mode);
                size = (unsigned long)st.st_size;
            }
            s->rpath[base] = '\0';
        }
        /* "d|f <size> <name>\n", the name %-encoded. */
        char row[24];
        pay_add(s, row, (size_t)fmrb_snprintf(row, sizeof(row), "%c %lu ", is_dir ? 'd' : 'f', size));
        pay_name(s, ent->d_name);
        pay_add(s, "\n", 1);
        count++;
    }
    closedir(dir);
    pay_flush(s);
    reply(s, seq, "OK %lu %08lx %lu", (unsigned long)s->pay_len, (unsigned long)s->pay_crc,
          (unsigned long)count);
}

static void cmd_read(serial_fs_t *s, uint32_t seq, char **tok)
{
    uint32_t off, len;
    if (!take_path(s, tok[0]) || !take_u32(tok[1], &off) || !take_u32(tok[2], &len) ||
        len > SERIAL_FS_READ_MAX) {
        reply(s, seq, "ERR arg read");
        return;
    }
    FILE *f = fopen(s->rpath, "rb");
    if (!f) { reply(s, seq, "ERR noent"); return; }
    struct stat st;
    unsigned long total = fstat(fileno(f), &st) == 0 ? (unsigned long)st.st_size : 0;
    if (off > total || fseek(f, (long)off, SEEK_SET) != 0) {
        fclose(f);
        reply(s, seq, "ERR arg offset");
        return;
    }
    pay_begin(s, seq);
    while (len > 0) {
        size_t want = sizeof(s->io) - s->io_len;
        if (want > len) want = len;
        size_t got = fread(s->io + s->io_len, 1, want, f);
        if (got == 0) break;
        s->io_len += got;
        len -= (uint32_t)got;
        if (s->io_len == sizeof(s->io)) pay_flush(s);
    }
    bool failed = ferror(f) != 0;
    fclose(f);
    pay_flush(s);
    if (failed) { reply(s, seq, "ERR io read"); return; }
    reply(s, seq, "OK %lu %08lx %lu", (unsigned long)s->pay_len, (unsigned long)s->pay_crc, total);
}

static void cmd_md5(serial_fs_t *s, uint32_t seq, const char *arg)
{
    if (!take_path(s, arg)) { reply(s, seq, "ERR arg path"); return; }
    FILE *f = fopen(s->rpath, "rb");
    if (!f) { reply(s, seq, "ERR noent"); return; }
    uint8_t d[16];
    uint32_t size = serial_fs_port_md5(f, s->io, sizeof(s->io), d);
    fclose(f);
    char hex[33];
    for (int i = 0; i < 16; i++) {
        hex[i * 2] = "0123456789abcdef"[d[i] >> 4];
        hex[i * 2 + 1] = "0123456789abcdef"[d[i] & 15];
    }
    hex[32] = '\0';
    reply(s, seq, "OK %lu %s", (unsigned long)size, hex);
}

static void cmd_mkdir(serial_fs_t *s, uint32_t seq, const char *arg)
{
    if (!take_path(s, arg)) { reply(s, seq, "ERR arg path"); return; }
    struct stat st;
    if (stat(s->rpath, &st) == 0 && S_ISDIR(st.st_mode)) { reply(s, seq, "OK existed"); return; }
    if (mkdir(s->rpath, 0777) != 0) { reply(s, seq, "ERR io mkdir"); return; }
    reply(s, seq, "OK made");
}

static void cmd_del(serial_fs_t *s, uint32_t seq, const char *arg)
{
    if (!take_path(s, arg)) { reply(s, seq, "ERR arg path"); return; }
    struct stat st;
    if (stat(s->rpath, &st) != 0) { reply(s, seq, "ERR noent"); return; }
    /* Whoever keeps the file open (the kanji dictionary) lets go first. */
    bool watched = !S_ISDIR(st.st_mode) && fmrb_hal_file_change(s->rpath, FMRB_FILE_CHANGE_BEGIN);
    int rc = S_ISDIR(st.st_mode) ? rmdir(s->rpath) : unlink(s->rpath);
    if (watched) {
        fmrb_hal_file_change(s->rpath, rc == 0 ? FMRB_FILE_CHANGE_REMOVED : FMRB_FILE_CHANGE_WRITTEN);
    }
    if (rc != 0) { reply(s, seq, "ERR io del"); return; }
    reply(s, seq, "OK");
}

static void cmd_df(serial_fs_t *s, uint32_t seq, const char *arg)
{
    if (!take_path(s, arg)) { reply(s, seq, "ERR arg path"); return; }
    uint64_t total = 0, free_bytes = 0;
    if (fmrb_hal_file_statfs(s->vpath, &total, &free_bytes) != FMRB_OK) {
        reply(s, seq, "ERR io df");
        return;
    }
    reply(s, seq, "OK %llu %llu", (unsigned long long)total, (unsigned long long)free_bytes);
}

static void write_drop(serial_fs_t *s)
{
    if (!s->wf) return;
    fclose(s->wf);
    s->wf = NULL;
    char part[SERIAL_FS_RPATH_MAX + 8];
    fmrb_snprintf(part, sizeof(part), "%s.part", s->wpath);
    unlink(part);
}

/* A file lands as <path>.part and replaces <path> only at wclose, once what
 * reached flash matches what the PC sent. */
static void cmd_wopen(serial_fs_t *s, uint32_t seq, const char *arg)
{
    write_drop(s);
    if (!take_path(s, arg) || strlen(s->rpath) + 6 > sizeof(s->wpath)) {
        reply(s, seq, "ERR arg path");
        return;
    }
    strcpy(s->wpath, s->rpath);
    char part[SERIAL_FS_RPATH_MAX + 8];
    fmrb_snprintf(part, sizeof(part), "%s.part", s->wpath);
    s->wf = fopen(part, "wb");
    if (!s->wf) { reply(s, seq, "ERR io open (directory missing?)"); return; }
    s->wsize = 0;
    reply(s, seq, "OK");
}

static void write_chunk_done(serial_fs_t *s)
{
    s->collecting = false;
    if (serial_fs_crc32(0, s->chunk, s->c_len) != s->c_crc) {
        reply(s, s->c_seq, "ERR crc");
        return;
    }
    if (fseek(s->wf, (long)s->c_off, SEEK_SET) != 0 ||
        fwrite(s->chunk, 1, s->c_len, s->wf) != s->c_len) {
        reply(s, s->c_seq, "ERR io write (disk full?)");
        return;
    }
    s->wsize = s->c_off + s->c_len;
    reply(s, s->c_seq, "OK %lu", (unsigned long)s->wsize);
}

static void cmd_write(serial_fs_t *s, uint32_t seq, char **tok, uint32_t now_ms)
{
    uint32_t off, len, crc;
    if (!take_u32(tok[0], &off) || !take_u32(tok[1], &len) || !take_hex32(tok[2], &crc) ||
        len > SERIAL_FS_CHUNK_MAX) {
        reply(s, seq, "ERR arg write");
        return;
    }
    if (!s->wf) { reply(s, seq, "ERR state no wopen"); return; }
    /* A chunk again (its answer was lost) or the next one; never a hole. */
    if (off > s->wsize) { reply(s, seq, "ERR arg offset"); return; }
    s->collecting = true;
    s->c_seq = seq;
    s->c_off = off;
    s->c_len = len;
    s->c_crc = crc;
    s->c_got = 0;
    s->c_ms = now_ms;
    if (len == 0) write_chunk_done(s);
}

static void cmd_wclose(serial_fs_t *s, uint32_t seq, char **tok)
{
    uint32_t size, crc;
    if (!take_u32(tok[0], &size) || !take_hex32(tok[1], &crc)) { reply(s, seq, "ERR arg wclose"); return; }
    if (!s->wf) { reply(s, seq, "ERR state no wopen"); return; }
    bool ok = fclose(s->wf) == 0;
    s->wf = NULL;
    char part[SERIAL_FS_RPATH_MAX + 8];
    fmrb_snprintf(part, sizeof(part), "%s.part", s->wpath);
    /* Read back what reached flash. */
    uint32_t got = 0, sum = 0;
    FILE *f = ok ? fopen(part, "rb") : NULL;
    if (f) {
        size_t n;
        while ((n = fread(s->io, 1, sizeof(s->io), f)) > 0) {
            sum = serial_fs_crc32(sum, s->io, n);
            got += (uint32_t)n;
        }
        fclose(f);
    }
    if (!f || got != size || sum != crc) {
        unlink(part);
        reply(s, seq, "ERR crc file (%lu bytes on the board)", (unsigned long)got);
        return;
    }
    bool watched = fmrb_hal_file_change(s->wpath, FMRB_FILE_CHANGE_BEGIN);
    bool old_gone = unlink(s->wpath) == 0;  /* rename does not replace on every filesystem here */
    if (rename(part, s->wpath) != 0) {
        unlink(part);
        if (watched) {
            fmrb_hal_file_change(s->wpath, old_gone ? FMRB_FILE_CHANGE_REMOVED : FMRB_FILE_CHANGE_WRITTEN);
        }
        reply(s, seq, "ERR io rename");
        return;
    }
    if (watched) fmrb_hal_file_change(s->wpath, FMRB_FILE_CHANGE_WRITTEN);
    reply(s, seq, "OK %lu", (unsigned long)got);
}

/* ---- the session ---- */

void serial_fs_init(serial_fs_t *s, uint32_t baud, uint32_t now_ms)
{
    memset(s, 0, sizeof(*s));
    s->baud = baud;
    s->baud_start = baud;
    s->last_ms = now_ms;
}

static void data_line(serial_fs_t *s, const char *b64, uint32_t now_ms)
{
    if (!s->collecting) return;
    long n = b64_decode(b64, strlen(b64), s->chunk + s->c_got, s->c_len - s->c_got);
    if (n < 0) {
        /* Spoiled, or more than was announced: the PC sends the chunk again. */
        s->collecting = false;
        reply(s, s->c_seq, "ERR crc");
        return;
    }
    s->c_got += (uint32_t)n;
    s->c_ms = now_ms;
    if (s->c_got == s->c_len) write_chunk_done(s);
}

void serial_fs_line(serial_fs_t *s, char *line, uint32_t now_ms)
{
    if (strncmp(line, "@fd ", 4) == 0) {
        data_line(s, line + 4, now_ms);
        return;
    }
    if (strncmp(line, "@fs ", 4) != 0) return;  /* not ours: noise on the line */
    size_t body = checked_len(line);
    if (body == 0) {
        /* Spoiled on the way: say so, so the PC asks again without waiting. */
        reply(s, 0, "ERR line");
        return;
    }
    line[body] = '\0';
    char *tok[MAX_TOKENS + 1];
    int nt = 0;
    for (char *p = strtok(line + 4, " "); p && nt < MAX_TOKENS; p = strtok(NULL, " ")) tok[nt++] = p;
    for (int i = nt; i <= MAX_TOKENS; i++) tok[i] = NULL;
    uint32_t seq;
    if (nt < 2 || !take_u32(tok[0], &seq)) return;
    s->last_ms = now_ms;
    s->baud_deadline = 0;           /* a good line at this speed settles it */
    s->collecting = false;          /* a command ends a chunk not finished */
    const char *cmd = tok[1];
    char **arg = tok + 2;
    if (strcmp(cmd, "hello") == 0) cmd_hello(s, seq);
    else if (strcmp(cmd, "ping") == 0) reply(s, seq, "OK");
    else if (strcmp(cmd, "baud") == 0) cmd_baud(s, seq, arg[0], now_ms);
    else if (strcmp(cmd, "list") == 0) cmd_list(s, seq, arg[0]);
    else if (strcmp(cmd, "read") == 0) cmd_read(s, seq, arg);
    else if (strcmp(cmd, "md5") == 0) cmd_md5(s, seq, arg[0]);
    else if (strcmp(cmd, "mkdir") == 0) cmd_mkdir(s, seq, arg[0]);
    else if (strcmp(cmd, "del") == 0) cmd_del(s, seq, arg[0]);
    else if (strcmp(cmd, "df") == 0) cmd_df(s, seq, arg[0]);
    else if (strcmp(cmd, "wopen") == 0) cmd_wopen(s, seq, arg[0]);
    else if (strcmp(cmd, "write") == 0) cmd_write(s, seq, arg, now_ms);
    else if (strcmp(cmd, "wclose") == 0) cmd_wclose(s, seq, arg);
    else if (strcmp(cmd, "reboot") == 0) {
        reply(s, seq, "OK");
        s->reboot = true;
        s->end = true;
        s->end_why = SERIAL_FS_END_REBOOT;
    } else if (strcmp(cmd, "bye") == 0) {
        reply(s, seq, "OK");
        s->end = true;
        s->end_why = SERIAL_FS_END_BYE;
    }
    else reply(s, seq, "ERR unknown %s", cmd);
}

void serial_fs_feed(serial_fs_t *s, const uint8_t *data, size_t n, uint32_t now_ms)
{
    for (size_t i = 0; i < n && !s->end; i++) {
        char c = (char)data[i];
        if (c == '\n') {
            if (!s->line_over) {
                if (s->line_len > 0 && s->line[s->line_len - 1] == '\r') s->line_len--;
                s->line[s->line_len] = '\0';
                serial_fs_line(s, s->line, now_ms);
            }
            s->line_len = 0;
            s->line_over = false;
        } else if (s->line_len + 1 < sizeof(s->line)) {
            s->line[s->line_len++] = c;
        } else {
            s->line_over = true;
        }
    }
}

void serial_fs_tick(serial_fs_t *s, uint32_t now_ms)
{
    if (s->baud_deadline != 0 && (int32_t)(now_ms - s->baud_deadline) >= 0) {
        s->baud_deadline = 0;
        if (serial_fs_port_set_baud(s->baud_old)) s->baud = s->baud_old;
        s->line_len = 0;
        s->line_over = false;
    }
    /* A PC that lost us at a faster speed (its answers dropped, it gave
     * up, a new tool came at the console's speed) finds us at the start's
     * speed again after a short silence, not only when the session ends. */
    if (s->baud_deadline == 0 && s->baud != s->baud_start &&
        now_ms - s->last_ms > SERIAL_FS_BAUD_IDLE_MS) {
        if (serial_fs_port_set_baud(s->baud_start)) {
            s->baud = s->baud_start;
            s->baud_backs++;
        }
        s->line_len = 0;
        s->line_over = false;
    }
    if (s->collecting && now_ms - s->c_ms > 3000) s->collecting = false;
    if (now_ms - s->last_ms > SERIAL_FS_IDLE_MS) {
        s->end = true;
        s->end_why = SERIAL_FS_END_IDLE;
    }
}

void serial_fs_finish(serial_fs_t *s)
{
    write_drop(s);
    s->collecting = false;
}
