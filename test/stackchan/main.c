// Host test of the StackChan API's rules (main/drivers/stackchan/
// stackchan_rules.c): the token, the request in flight, when to restart.
//   rake stackchan:test

#include "stackchan_rules.h"

#include <stdio.h>
#include <string.h>

int s_fail, s_run;
void test_motion(void);   // motion.c
void test_show(void);     // show.c
void test_sound(void);    // sound.c
void test_sense(void);    // sense.c
#define CHECK(c) do { s_run++; if (!(c)) { s_fail++; printf("%s:%d: %s\n", __FILE__, __LINE__, #c); } } while (0)

static void test_token(void)
{
    char g[SC_TOKEN_CAP], w[SC_TOKEN_CAP] = "abc-123";
    CHECK(sc_bearer("Bearer abc-123", g) && sc_token_equal(g, w));
    CHECK(sc_bearer("bearer   abc-123  ", g) && sc_token_equal(g, w));
    CHECK(sc_bearer("Bearer abc-124", g) && !sc_token_equal(g, w));
    CHECK(sc_bearer("Bearer abc-12", g) && !sc_token_equal(g, w));
    CHECK(sc_bearer("Bearer abc-1234", g) && !sc_token_equal(g, w));
    CHECK(!sc_bearer(NULL, g) && !sc_token_equal(g, w));
    CHECK(!sc_bearer("", g));
    CHECK(!sc_bearer("Bearer", g));
    CHECK(!sc_bearer("Bearer   ", g));
    CHECK(!sc_bearer("Bearerabc-123", g));
    CHECK(!sc_bearer("Basic abc-123", g));
    // No token on the board: nothing opens it, an empty one least of all.
    char none[SC_TOKEN_CAP] = { 0 };
    CHECK(!sc_token_equal(none, none));
    CHECK(sc_bearer("Bearer abc-123", g) && !sc_token_equal(g, none));
    // The longest, and one more.
    char h[SC_TOKEN_CAP + 16] = "Bearer ";
    memset(h + 7, 'x', SC_TOKEN_CAP - 1);
    h[7 + SC_TOKEN_CAP - 1] = '\0';
    CHECK(sc_bearer(h, g) && strlen(g) == SC_TOKEN_CAP - 1);
    strcat(h, "x");
    CHECK(!sc_bearer(h, g) && g[0] == '\0');
}

static void test_box(void)
{
    static sc_box_t b;
    CHECK(!sc_box_take(&b));
    const uint32_t a = sc_box_ask(&b, "/face", "{}", 2);
    CHECK(a != 0);
    CHECK(!sc_box_answer(&b, a, 200, "early", 5));   // not taken yet
    CHECK(sc_box_take(&b) && !sc_box_take(&b));
    CHECK(strcmp(b.path, "/face") == 0 && b.body_len == 2);
    CHECK(sc_box_answer(&b, a, 200, "one", 3));
    CHECK(!sc_box_answer(&b, a, 200, "two", 3));     // once
    CHECK(sc_box_finish(&b, a) && strcmp(b.answer, "one") == 0 && b.status == 200);

    // Given up before the app looked: it never sees it.
    const uint32_t c = sc_box_ask(&b, "/face", "x", 1);
    CHECK(c != a && !sc_box_finish(&b, c) && !sc_box_take(&b));

    // Given up while the app works: its answer does not reach the next one.
    const uint32_t d = sc_box_ask(&b, "/face", "d", 1);
    CHECK(sc_box_take(&b) && !sc_box_finish(&b, d));
    CHECK(!sc_box_answer(&b, d, 200, "late", 4));
    const uint32_t e = sc_box_ask(&b, "/face", "e", 1);
    CHECK(!sc_box_answer(&b, d, 200, "late", 4));
    CHECK(sc_box_take(&b) && !sc_box_answer(&b, d, 200, "late", 4));
    CHECK(sc_box_answer(&b, e, 400, "e", 1));
    CHECK(sc_box_finish(&b, e) && b.status == 400 && strcmp(b.answer, "e") == 0);

    // Sizes, and the number never becomes 0.
    char big[SC_BODY_CAP] = { 0 };
    CHECK(sc_box_ask(&b, "/face", big, SC_BODY_CAP) == 0);
    CHECK(sc_box_ask(&b, "/0123456789abcdef", "", 0) == 0);
    const uint32_t f = sc_box_ask(&b, "/face", big, SC_BODY_CAP - 1);
    CHECK(f && sc_box_take(&b) && !sc_box_answer(&b, f, 200, big, SC_ANSWER_CAP));
    b.id = 0x7FFFFFFFu;
    CHECK(sc_box_ask(&b, "/face", "", 0) == 1);
}

static void test_watch(void)
{
    sc_watch_state_t s = { 0 };
    sc_watch_in_t in = { .app_serves = true, .app_there = true, .app_beat_ms = 1000, .httpd_on = true, .httpd_ok_ms = 1000 };
    CHECK(sc_watch_step(&s, 30999, &in) == SC_WATCH_OK);
    CHECK(sc_watch_step(&s, 31000, &in) == SC_WATCH_APP_HUNG);
    in.app_beat_ms = 60000;
    CHECK(sc_watch_step(&s, 60999, &in) == SC_WATCH_OK);
    CHECK(sc_watch_step(&s, 61000, &in) == SC_WATCH_HTTPD_HUNG);
    in.httpd_on = false;   // no WiFi, no server: nothing to answer
    CHECK(sc_watch_step(&s, 61000, &in) == SC_WATCH_OK);

    // Stopped by hand: never.
    in.app_serves = false;
    CHECK(sc_watch_step(&s, 500000, &in) == SC_WATCH_OK);
    // Died: 30 seconds for another to take its place.
    in.app_there = false;
    CHECK(sc_watch_step(&s, 600000, &in) == SC_WATCH_OK);
    CHECK(sc_watch_step(&s, 629999, &in) == SC_WATCH_OK);
    in.app_there = true;
    CHECK(sc_watch_step(&s, 630000, &in) == SC_WATCH_OK);
    in.app_there = false;
    CHECK(sc_watch_step(&s, 640000, &in) == SC_WATCH_OK);
    CHECK(sc_watch_step(&s, 670000, &in) == SC_WATCH_APP_GONE);

    // The clock goes around after 49 days.
    sc_watch_state_t r = { 0 };
    in = (sc_watch_in_t){ .app_serves = true, .app_there = true, .app_beat_ms = 0xFFFFFF00u, .httpd_on = true, .httpd_ok_ms = 0xFFFFFF00u };
    CHECK(sc_watch_step(&r, 0x100, &in) == SC_WATCH_OK);
    CHECK(sc_watch_step(&r, 30000, &in) == SC_WATCH_APP_HUNG);
}

static void test_boots(void)
{
    sc_boots_t b;
    memset(&b, 0xA5, sizeof(b));                 // power came on: anything
    CHECK(sc_boots_begin(&b, true) == 0);
    for (uint32_t i = 1; i <= SC_RESTARTS_MAX; i++) {
        CHECK(sc_boots_take(&b));
        CHECK(sc_boots_begin(&b, false) == i);
    }
    CHECK(!sc_boots_take(&b));                   // stays and says why
    CHECK(sc_boots_begin(&b, true) == SC_RESTARTS_MAX);   // a crash keeps the count
    CHECK(!sc_boots_take(&b));
    CHECK(sc_boots_begin(&b, false) == 0);       // somebody reset it
    CHECK(sc_boots_take(&b) && sc_boots_begin(&b, false) == 1);
    sc_boots_settle(&b);                         // five minutes later
    CHECK(sc_boots_take(&b) && b.count == 1);
}

int main(void)
{
    test_token();
    test_box();
    test_watch();
    test_boots();
    test_motion();
    test_show();
    test_sound();
    test_sense();
    printf("stackchan: %d checks, %d failed\n", s_run, s_fail);
    return s_fail ? 1 : 0;
}
