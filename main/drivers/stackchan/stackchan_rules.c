// The StackChan API's rules (stackchan_rules.h): the token, the request in
// flight, the restarts. No hardware, no locks, no log.

#include "stackchan_rules.h"

#include <string.h>

bool sc_bearer(const char *header, char out[SC_TOKEN_CAP])
{
    static const char scheme[] = "bearer";
    memset(out, 0, SC_TOKEN_CAP);
    if (!header) return false;
    for (size_t i = 0; i < sizeof(scheme) - 1; i++) {
        char c = header[i];
        if (c >= 'A' && c <= 'Z') c = (char)(c - 'A' + 'a');
        if (c != scheme[i]) return false;
    }
    const char *p = header + sizeof(scheme) - 1;
    if (*p != ' ') return false;
    while (*p == ' ') p++;
    size_t n = strlen(p);
    while (n > 0 && p[n - 1] == ' ') n--;
    if (n == 0 || n >= SC_TOKEN_CAP) return false;
    memcpy(out, p, n);
    return true;
}

bool sc_token_equal(const char given[SC_TOKEN_CAP], const char want[SC_TOKEN_CAP])
{
    // volatile: the loop may not be cut short once a difference is known.
    volatile uint8_t diff = 0;
    for (size_t i = 0; i < SC_TOKEN_CAP; i++) diff |= (uint8_t)(given[i] ^ want[i]);
    return (diff == 0) & (want[0] != '\0');
}

uint32_t sc_box_ask(sc_box_t *b, const char *path, const char *body, size_t len)
{
    b->state = SC_BOX_IDLE;
    const size_t pn = strlen(path);
    if (pn >= sizeof(b->path) || len >= sizeof(b->body)) return 0;
    memcpy(b->path, path, pn + 1);
    memcpy(b->body, body, len);
    b->body[len] = '\0';
    b->body_len = len;
    b->status = 0;
    b->answer[0] = '\0';
    // Kept inside 31 bits, so it is a small positive Integer for Ruby.
    b->id = (b->id + 1) & 0x7FFFFFFFu;
    if (b->id == 0) b->id = 1;
    b->state = SC_BOX_ASKED;
    return b->id;
}

bool sc_box_take(sc_box_t *b)
{
    if (b->state != SC_BOX_ASKED) return false;
    b->state = SC_BOX_TAKEN;
    return true;
}

bool sc_box_answer(sc_box_t *b, uint32_t id, int status, const char *json, size_t len)
{
    if (b->state != SC_BOX_TAKEN || b->id != id || len >= sizeof(b->answer)) return false;
    memcpy(b->answer, json, len);
    b->answer[len] = '\0';
    b->status = status;
    b->state = SC_BOX_ANSWERED;
    return true;
}

bool sc_box_finish(sc_box_t *b, uint32_t id)
{
    if (b->id != id) return false;
    const bool answered = b->state == SC_BOX_ANSWERED;
    b->state = SC_BOX_IDLE;
    return answered;
}

sc_watch_t sc_watch_step(sc_watch_state_t *s, uint32_t now_ms, const sc_watch_in_t *in)
{
    if (in->app_there) {
        s->gone = false;
    } else if (!s->gone) {
        s->gone = true;
        s->gone_ms = now_ms;
    }
    if (in->httpd_on && now_ms - in->httpd_ok_ms >= SC_HTTPD_LIMIT_MS) return SC_WATCH_HTTPD_HUNG;
    if (in->app_serves && now_ms - in->app_beat_ms >= SC_APP_LIMIT_MS) return SC_WATCH_APP_HUNG;
    if (s->gone && now_ms - s->gone_ms >= SC_GONE_LIMIT_MS) return SC_WATCH_APP_GONE;
    return SC_WATCH_OK;
}

#define SC_BOOTS_MAGIC 0x53434254u

static void boots_seal(sc_boots_t *b)
{
    b->magic = SC_BOOTS_MAGIC;
    b->check = ~(b->magic ^ b->count ^ (b->ours << 16));
}

uint32_t sc_boots_begin(sc_boots_t *b, bool crashed)
{
    // After a power cycle the memory holds anything.
    const bool valid = b->magic == SC_BOOTS_MAGIC &&
                       b->check == ~(b->magic ^ b->count ^ (b->ours << 16));
    if (!valid || !(b->ours || crashed)) b->count = 0;
    b->ours = 0;
    boots_seal(b);
    return b->count;
}

bool sc_boots_take(sc_boots_t *b)
{
    if (b->count >= SC_RESTARTS_MAX) return false;
    b->count++;
    b->ours = 1;
    boots_seal(b);
    return true;
}

void sc_boots_settle(sc_boots_t *b)
{
    b->count = 0;
    b->ours = 0;
    boots_seal(b);
}
