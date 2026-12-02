/*
 * sys_linux_pw.c - the volume through the desktop's sound server
 * (doc/linux_native, L14): PipeWire's wpctl, else PulseAudio's pactl (also
 * PipeWire's pipewire-pulse), on the default output. See sys_linux.h.
 *
 * Neither has a D-Bus interface for this, and their libraries are a large
 * dependency for two numbers: the tools are run instead, on a thread of
 * their own, never on a FreeRTOS task. The value the desktop reads is the
 * last one known (read again when asked for and older than 2 s); a change
 * is taken at once into it and handed to the thread, which runs the tool.
 *
 * The tools run without DISPLAY (pactl, as any PulseAudio client, reads
 * its settings from the X server named there: in the compositor that is
 * our own Xwayland, which a call from the main thread before the event
 * loop runs would wait for, and which a later one would start for
 * nothing) and in the C locale (pactl's words are translated otherwise).
 *
 * audio.output (sys_linux_pw_choose_sink): the sink the sound goes to,
 * from `pactl list sinks` (PulseAudio, or PipeWire's pipewire-pulse); when
 * one is chosen, the volume is that sink's, through pactl. With "display"
 * and no HDMI sink at all, a card on its analog profile is switched to an
 * HDMI one first (`pactl list cards`), and back at a clean exit.
 */

#define _GNU_SOURCE
#include "sys_linux.h"

#include <errno.h>
#include <fcntl.h>
#include <poll.h>
#include <pthread.h>
#include <signal.h>
#include <spawn.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <strings.h>
#include <sys/wait.h>
#include <time.h>
#include <unistd.h>

extern char **environ;

#define STALE_MS 2000
#define TOOL_MS 1500

typedef enum { PW_NONE = 0, PW_WPCTL, PW_PACTL } pw_tool_t;

static struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    pw_tool_t tool;
    double volume;          /* 0.0 - 1.0 */
    bool muted;
    uint64_t read_ms;
    bool want_read;
    bool want_volume;
    double set_volume;
    bool want_mute;
    bool set_mute;
    bool started;
    char sink[128];         /* audio.output's sink, "" the default one */
} s_pw = { .lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER };

static uint64_t ms_now(void)
{
    struct timespec ts;
    clock_gettime(CLOCK_MONOTONIC, &ts);
    return (uint64_t)ts.tv_sec * 1000u + (uint64_t)(ts.tv_nsec / 1000000);
}

/* ---- the tools' output ---- */

bool sys_linux_pw_parse_wpctl(const char *out, double *volume, bool *muted)
{
    const char *p = strstr(out, "Volume:");
    if (p == NULL) return false;
    char *end = NULL;
    double v = strtod(p + 7, &end);
    if (end == p + 7) return false;
    *volume = v;
    *muted = strstr(end, "[MUTED]") != NULL;
    return true;
}

bool sys_linux_pw_parse_pactl_volume(const char *out, int *percent)
{
    /* "Volume: front-left: 26214 /  40% / -23.88 dB, front-right: ..." :
     * the first percentage */
    const char *p = strstr(out, "Volume:");
    if (p == NULL) return false;
    const char *pc = strchr(p, '%');
    if (pc == NULL) return false;
    const char *s = pc;
    while (s > p && s[-1] >= '0' && s[-1] <= '9') s--;
    if (s == pc) return false;
    *percent = atoi(s);
    return true;
}

bool sys_linux_pw_parse_pactl_mute(const char *out, bool *muted)
{
    const char *p = strstr(out, "Mute:");
    if (p == NULL) return false;
    p += 5;
    while (*p == ' ') p++;
    if (strncmp(p, "yes", 3) == 0) *muted = true;
    else if (strncmp(p, "no", 2) == 0) *muted = false;
    else return false;
    return true;
}

int sys_linux_pw_step(double volume, int max_step)
{
    if (volume < 0) volume = 0;
    if (volume > 1) volume = 1;
    int s = (int)(volume * max_step + 0.5);
    return s > max_step ? max_step : s;
}

/* ---- running a tool ---- */

/* The tools' environment: ours without DISPLAY and the locale (see the
 * top), in the C locale. Freed with free(). */
static char **tool_env(void)
{
    size_t n = 0;
    while (environ != NULL && environ[n] != NULL) n++;
    char **env = malloc((n + 2) * sizeof(*env));
    if (env == NULL) return NULL;
    size_t k = 0;
    for (size_t i = 0; i < n; i++) {
        const char *e = environ[i];
        if (strncmp(e, "DISPLAY=", 8) == 0 || strncmp(e, "LC_ALL=", 7) == 0 || strncmp(e, "LANGUAGE=", 9) == 0) {
            continue;
        }
        env[k++] = (char *)e;
    }
    env[k++] = (char *)"LC_ALL=C";
    env[k] = NULL;
    return env;
}

/* Runs argv with its output into out (cut to cap), at most TOOL_MS. The
 * exit status, or -1 when it did not run or end in time. */
static int run_tool(char *const argv[], char *out, size_t cap)
{
    int p[2];
    if (pipe2(p, O_CLOEXEC) != 0) return -1;
    posix_spawn_file_actions_t fa;
    posix_spawn_file_actions_init(&fa);
    posix_spawn_file_actions_adddup2(&fa, p[1], 1);
    posix_spawn_file_actions_addopen(&fa, 2, "/dev/null", O_WRONLY, 0);
    posix_spawn_file_actions_addopen(&fa, 0, "/dev/null", O_RDONLY, 0);
    posix_spawn_file_actions_addclosefrom_np(&fa, 3);
    posix_spawnattr_t at;
    posix_spawnattr_init(&at);
    sigset_t none;
    sigemptyset(&none);
    posix_spawnattr_setsigmask(&at, &none);
    sigset_t all;
    sigfillset(&all);
    posix_spawnattr_setsigdefault(&at, &all);
    posix_spawnattr_setflags(&at, POSIX_SPAWN_SETSIGMASK | POSIX_SPAWN_SETSIGDEF);
    pid_t pid = 0;
    char **env = tool_env();
    int rc = posix_spawnp(&pid, argv[0], &fa, &at, argv, env != NULL ? env : environ);
    free(env);
    posix_spawn_file_actions_destroy(&fa);
    posix_spawnattr_destroy(&at);
    close(p[1]);
    if (rc != 0) {
        close(p[0]);
        return -1;
    }
    size_t n = 0;
    uint64_t end = ms_now() + TOOL_MS;
    for (;;) {
        uint64_t now = ms_now();
        if (now >= end) break;
        struct pollfd pf = { .fd = p[0], .events = POLLIN };
        if (poll(&pf, 1, (int)(end - now)) <= 0) break;
        char tmp[256];
        ssize_t got = read(p[0], tmp, sizeof(tmp));
        if (got <= 0) break;
        for (ssize_t i = 0; i < got && n + 1 < cap; i++) out[n++] = tmp[i];
    }
    out[cap > 0 ? n : 0] = '\0';
    close(p[0]);
    int status = 0;
    for (int i = 0; i < 50; i++) {
        pid_t w = waitpid(pid, &status, WNOHANG);
        if (w == pid) return WIFEXITED(status) ? WEXITSTATUS(status) : -1;
        if (w < 0) return -1;
        struct timespec ts = { 0, 20 * 1000000 };
        nanosleep(&ts, NULL);
    }
    kill(pid, SIGKILL);
    waitpid(pid, &status, 0);
    return -1;
}

/* The sink pactl works on, into buf: audio.output's (set before open, and
 * again when the picture moves to another output), else the default. */
static char *pactl_sink(char *buf, size_t cap)
{
    pthread_mutex_lock(&s_pw.lock);
    snprintf(buf, cap, "%s", s_pw.sink[0] != '\0' ? s_pw.sink : "@DEFAULT_SINK@");
    pthread_mutex_unlock(&s_pw.lock);
    return buf;
}

static bool read_now(pw_tool_t tool, double *volume, bool *muted)
{
    char out[512];
    if (tool == PW_WPCTL) {
        char *const argv[] = { "wpctl", "get-volume", "@DEFAULT_AUDIO_SINK@", NULL };
        return run_tool(argv, out, sizeof(out)) == 0 && sys_linux_pw_parse_wpctl(out, volume, muted);
    }
    if (tool == PW_PACTL) {
        char sk[128];
        pactl_sink(sk, sizeof(sk));
        char *const av[] = { "pactl", "get-sink-volume", sk, NULL };
        int pc = 0;
        if (run_tool(av, out, sizeof(out)) != 0 || !sys_linux_pw_parse_pactl_volume(out, &pc)) return false;
        char *const am[] = { "pactl", "get-sink-mute", sk, NULL };
        bool mu = false;
        if (run_tool(am, out, sizeof(out)) != 0 || !sys_linux_pw_parse_pactl_mute(out, &mu)) return false;
        *volume = pc / 100.0;
        *muted = mu;
        return true;
    }
    return false;
}

static void set_now(pw_tool_t tool, bool volume, double v, bool mute, bool m)
{
    char out[128], arg[32];
    if (tool == PW_WPCTL) {
        if (volume) {
            snprintf(arg, sizeof(arg), "%.2f", v);
            char *const argv[] = { "wpctl", "set-volume", "@DEFAULT_AUDIO_SINK@", arg, NULL };
            run_tool(argv, out, sizeof(out));
        }
        if (mute) {
            char *const argv[] = { "wpctl", "set-mute", "@DEFAULT_AUDIO_SINK@", m ? "1" : "0", NULL };
            run_tool(argv, out, sizeof(out));
        }
    } else if (tool == PW_PACTL) {
        char sk[128];
        pactl_sink(sk, sizeof(sk));
        if (volume) {
            snprintf(arg, sizeof(arg), "%d%%", (int)(v * 100 + 0.5));
            char *const argv[] = { "pactl", "set-sink-volume", sk, arg, NULL };
            run_tool(argv, out, sizeof(out));
        }
        if (mute) {
            char *const argv[] = { "pactl", "set-sink-mute", sk, m ? "1" : "0", NULL };
            run_tool(argv, out, sizeof(out));
        }
    }
}

static void *worker(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&s_pw.lock);
    for (;;) {
        while (!s_pw.want_read && !s_pw.want_volume && !s_pw.want_mute) pthread_cond_wait(&s_pw.cond, &s_pw.lock);
        bool wv = s_pw.want_volume, wm = s_pw.want_mute;
        double v = s_pw.set_volume;
        bool m = s_pw.set_mute;
        s_pw.want_volume = s_pw.want_mute = false;
        s_pw.want_read = false;
        pw_tool_t tool = s_pw.tool;
        pthread_mutex_unlock(&s_pw.lock);
        if (wv || wm) set_now(tool, wv, v, wm, m);
        double rv = 0;
        bool rm = false;
        bool ok = read_now(tool, &rv, &rm);
        pthread_mutex_lock(&s_pw.lock);
        /* A change asked for meanwhile wins over what was read. */
        if (ok && !s_pw.want_volume && !s_pw.want_mute) {
            s_pw.volume = rv;
            s_pw.muted = rm;
        }
        s_pw.read_ms = ms_now();
    }
    return NULL;
}

bool sys_linux_pw_open(char *why, size_t cap)
{
    double v = 0;
    bool m = false;
    pw_tool_t tool = PW_NONE;
    /* audio.output's sink is named to pactl (wpctl takes the default or
     * an id). */
    if (s_pw.sink[0] != '\0' && read_now(PW_PACTL, &v, &m)) tool = PW_PACTL;
    else if (read_now(PW_WPCTL, &v, &m)) tool = PW_WPCTL;
    else if (read_now(PW_PACTL, &v, &m)) tool = PW_PACTL;
    if (tool == PW_NONE) {
        snprintf(why, cap, "no PipeWire (wpctl) or PulseAudio (pactl) answered");
        return false;
    }
    pthread_mutex_lock(&s_pw.lock);
    s_pw.tool = tool;
    s_pw.volume = v;
    s_pw.muted = m;
    s_pw.read_ms = ms_now();
    pthread_mutex_unlock(&s_pw.lock);
    pthread_t t;
    if (pthread_create(&t, NULL, worker, NULL) != 0) {
        snprintf(why, cap, "no thread");
        s_pw.tool = PW_NONE;
        return false;
    }
    pthread_detach(t);
    s_pw.started = true;
    return true;
}

const char *sys_linux_pw_name(void)
{
    switch (s_pw.tool) {
    case PW_WPCTL: return "PipeWire (wpctl) on the default output";
    case PW_PACTL: return s_pw.sink[0] != '\0' ? "PulseAudio (pactl) on audio.output's sink"
                                                : "PulseAudio (pactl) on the default output";
    default: return "none";
    }
}

bool sys_linux_pw_active(void)
{
    return s_pw.started && s_pw.tool != PW_NONE;
}

bool sys_linux_pw_get(int *step, bool *muted, int max_step)
{
    if (!sys_linux_pw_active()) return false;
    pthread_mutex_lock(&s_pw.lock);
    if (step) *step = sys_linux_pw_step(s_pw.volume, max_step);
    if (muted) *muted = s_pw.muted;
    if (ms_now() - s_pw.read_ms >= STALE_MS && !s_pw.want_read) {
        s_pw.want_read = true;
        pthread_cond_signal(&s_pw.cond);
    }
    pthread_mutex_unlock(&s_pw.lock);
    return true;
}

bool sys_linux_pw_set(int step, int max_step)
{
    if (!sys_linux_pw_active() || max_step <= 0) return false;
    pthread_mutex_lock(&s_pw.lock);
    s_pw.volume = (double)step / max_step;
    s_pw.set_volume = s_pw.volume;
    s_pw.want_volume = true;
    pthread_cond_signal(&s_pw.cond);
    pthread_mutex_unlock(&s_pw.lock);
    return true;
}

bool sys_linux_pw_mute(bool on)
{
    if (!sys_linux_pw_active()) return false;
    pthread_mutex_lock(&s_pw.lock);
    s_pw.muted = on;
    s_pw.set_mute = on;
    s_pw.want_mute = true;
    pthread_cond_signal(&s_pw.cond);
    pthread_mutex_unlock(&s_pw.lock);
    return true;
}

/* ---- audio.output: the sink the sound goes to ---- */

static bool has_ci(const char *s, size_t len, const char *needle)
{
    size_t nl = strlen(needle);
    for (size_t i = 0; i + nl <= len; i++) {
        if (strncasecmp(s + i, needle, nl) == 0) return true;
    }
    return false;
}

/* The value after "key: " on a line of [b, e) (one tab-indented line of a
 * sink's block), into out. */
static bool block_value(const char *b, const char *e, const char *key, char *out, size_t cap)
{
    size_t kl = strlen(key);
    for (const char *p = b; p < e;) {
        const char *nl = memchr(p, '\n', (size_t)(e - p));
        const char *le = nl != NULL ? nl : e;
        const char *q = p;
        while (q < le && (*q == '\t' || *q == ' ')) q++;
        if ((size_t)(le - q) > kl + 1 && strncmp(q, key, kl) == 0 && q[kl] == ':') {
            q += kl + 1;
            while (q < le && *q == ' ') q++;
            size_t n = (size_t)(le - q);
            if (n >= cap) n = cap - 1;
            memcpy(out, q, n);
            out[n] = '\0';
            return true;
        }
        p = le + 1;
    }
    return false;
}

/* The connector number a sink is for: "hdmi-output-N" (0 based), "HDMI N",
 * "HDMIN" or "DisplayPort N" in its port or description; 0 none. */
static int sink_number(const char *port, const char *desc)
{
    const char *texts[2] = { port, desc };
    for (int t = 0; t < 2; t++) {
        const char *s = texts[t];
        for (size_t i = 0; s[i] != '\0'; i++) {
            if (strncasecmp(s + i, "hdmi-output-", 12) == 0 && s[i + 12] >= '0' && s[i + 12] <= '9') {
                return atoi(s + i + 12) + 1;
            }
            size_t w = strncasecmp(s + i, "displayport", 11) == 0 ? 11 : strncasecmp(s + i, "hdmi", 4) == 0 ? 4 : 0;
            if (w == 0) continue;
            const char *q = s + i + w;
            if (*q == ' ') q++;
            if (*q >= '1' && *q <= '9') return atoi(q);
        }
    }
    return 0;
}

/* The number of a DRM connector's name ("HDMI-A-2" 2, "DP-1" 1), 0 none;
 * whether it carries sound at all (HDMI or DisplayPort, not eDP). */
static bool output_digital(const char *output, int *number)
{
    *number = 0;
    if (output == NULL) return false;
    bool hdmi = strncmp(output, "HDMI", 4) == 0, dp = strncmp(output, "DP-", 3) == 0;
    if (!hdmi && !dp) return false;
    const char *dash = strrchr(output, '-');
    if (dash != NULL && dash[1] >= '0' && dash[1] <= '9') *number = atoi(dash + 1);
    return true;
}

bool sys_linux_pw_pick_sink(const char *list, const char *want, const char *output, char *sink, size_t cap,
                            char *why, size_t why_cap)
{
    sink[0] = '\0';
    bool display = strcmp(want, "display") == 0;
    int out_n = 0;
    if (display && !output_digital(output, &out_n)) {
        snprintf(why, why_cap, "the picture is on %s, not an HDMI or DisplayPort output",
                 output != NULL && output[0] != '\0' ? output : "no named output");
        return false;
    }
    /* The best so far: available 3, unknown 2 (the server cannot tell),
     * not available 0 (not taken); a number like the connector's +1. */
    int best = 0, n_digital = 0;
    const char *p = list;
    while ((p = strstr(p, "Sink #")) != NULL) {
        const char *e = strstr(p + 6, "\nSink #");
        if (e == NULL) e = p + strlen(p);
        char name[128] = "", desc[160] = "", port[96] = "";
        block_value(p, e, "Name", name, sizeof(name));
        block_value(p, e, "Description", desc, sizeof(desc));
        block_value(p, e, "Active Port", port, sizeof(port));
        if (!display) {
            if (strcmp(name, want) == 0) {
                snprintf(sink, cap, "%s", name);
                snprintf(why, why_cap, "%s (%s)", name, desc);
                return true;
            }
            p = e;
            continue;
        }
        bool digital = has_ci(name, strlen(name), "hdmi") || has_ci(desc, strlen(desc), "hdmi") ||
                       has_ci(desc, strlen(desc), "displayport") || has_ci(port, strlen(port), "hdmi");
        if (!digital || name[0] == '\0') {
            p = e;
            continue;
        }
        n_digital++;
        /* The active port's own line in Ports: "\t\t<port>: ... available)". */
        int score = 2;
        if (port[0] != '\0') {
            char key[100];
            snprintf(key, sizeof(key), "\t\t%s: ", port);
            const char *pl = strstr(p, key);
            if (pl != NULL && pl < e) {
                const char *le = strchr(pl, '\n');
                size_t ll = le != NULL && le < e ? (size_t)(le - pl) : (size_t)(e - pl);
                if (has_ci(pl, ll, "not available")) score = 0;
                else if (has_ci(pl, ll, "availability unknown")) score = 2;
                else if (has_ci(pl, ll, "available")) score = 3;
            }
        }
        if (score > 0 && out_n > 0 && sink_number(port, desc) == out_n) score += 1;
        /* Numbers break a tie, never availability: 3 beats 2 + 1. */
        int rank = score >= 3 ? score + 10 : score;
        if (score > 0 && rank > best) {
            best = rank;
            snprintf(sink, cap, "%s", name);
            snprintf(why, why_cap, "%s (%s, %s)", name, desc,
                     score >= 3 ? "available" : "availability not known");
        }
        p = e;
    }
    if (sink[0] != '\0') return true;
    if (!display) snprintf(why, why_cap, "no sink named %s", want);
    else if (n_digital == 0) snprintf(why, why_cap, "no HDMI or DisplayPort sink (the card's profile may leave it out)");
    else snprintf(why, why_cap, "the HDMI sinks (%d) say not available (a monitor without speakers?)", n_digital);
    return false;
}

/* ---- audio.output "display" without an HDMI sink: the card's profile ---- */

/* The profile part starting with kind ("output:" or "input:") of a
 * profile's name ("output:hdmi-stereo+input:analog-stereo"), into out; ""
 * none. false when there are two of that kind. */
static bool profile_part(const char *profile, const char *kind, char *out, size_t cap)
{
    out[0] = '\0';
    size_t kl = strlen(kind);
    int n = 0;
    for (const char *p = profile; *p != '\0';) {
        const char *plus = strchr(p, '+');
        size_t len = plus != NULL ? (size_t)(plus - p) : strlen(p);
        if (len >= kl && strncmp(p, kind, kl) == 0) {
            n++;
            size_t c = len < cap ? len : cap - 1;
            memcpy(out, p, c);
            out[c] = '\0';
        }
        p += len;
        if (*p == '+') p++;
    }
    return n <= 1;
}

/* The connector number of an HDMI output profile part: "output:hdmi-stereo"
 * 1, "output:hdmi-stereo-extraN" N + 1 (ALSA's HDMI devices in order). */
static int profile_number(const char *out_part)
{
    const char *x = strstr(out_part, "-extra");
    if (x == NULL) return 1;
    return x[6] >= '0' && x[6] <= '9' ? atoi(x + 6) + 1 : 0;
}

bool sys_linux_pw_pick_profile(const char *cards, const char *output, char *card, size_t card_cap, char *profile,
                               size_t profile_cap, char *active, size_t active_cap)
{
    card[0] = profile[0] = active[0] = '\0';
    int out_n = 0;
    if (!output_digital(output, &out_n)) return false;
    long best = -1;
    const char *p = cards;
    while ((p = strstr(p, "Card #")) != NULL) {
        const char *e = strstr(p + 6, "\nCard #");
        if (e == NULL) e = p + strlen(p);
        char name[128] = "", act[128] = "", act_in[128] = "";
        block_value(p, e, "Name", name, sizeof(name));
        block_value(p, e, "Active Profile", act, sizeof(act));
        profile_part(act, "input:", act_in, sizeof(act_in));
        const char *pl = strstr(p, "\n\tProfiles:\n");
        if (name[0] == '\0' || pl == NULL || pl >= e) {
            p = e;
            continue;
        }
        /* The profiles: "\t\t<name>: <description> (sinks: 1, sources: 1,
         * priority: 5965, available: yes)", one per line. */
        for (const char *l = pl + 12; l < e && strncmp(l, "\t\t", 2) == 0;) {
            const char *le = memchr(l, '\n', (size_t)(e - l));
            if (le == NULL) le = e;
            const char *q = l + 2;
            const char *colon = NULL;
            for (const char *c = q; c + 1 < le; c++) {
                if (c[0] == ':' && c[1] == ' ') {
                    colon = c;
                    break;
                }
            }
            char prof[128] = "", out_part[128], in_part[128];
            if (colon != NULL && (size_t)(colon - q) < sizeof(prof)) {
                memcpy(prof, q, (size_t)(colon - q));
                prof[colon - q] = '\0';
            }
            size_t ll = (size_t)(le - l);
            bool usable = prof[0] != '\0' && strcmp(prof, act) != 0 &&
                          profile_part(prof, "output:", out_part, sizeof(out_part)) &&
                          profile_part(prof, "input:", in_part, sizeof(in_part)) &&
                          strncmp(out_part, "output:hdmi-", 12) == 0 && !has_ci(l, ll, "available: no");
            if (usable) {
                /* Available first (unknown after), then the connector's
                 * number, then the input kept as it was (an input over
                 * none), then stereo over surround, then the card's own
                 * priority. */
                const char *pr = strstr(l, "priority: ");
                long prio = pr != NULL && pr < le ? atol(pr + 10) : 0;
                if (prio < 0) prio = 0;
                if (prio > 99999) prio = 99999;
                long score = 0;
                if (has_ci(l, ll, "available: yes")) score += 1000;
                if (out_n > 0 && profile_number(out_part) == out_n) score += 500;
                if (in_part[0] != '\0' && strcmp(in_part, act_in) == 0) score += 200;
                else if (in_part[0] != '\0') score += 100;
                if (strncmp(out_part, "output:hdmi-stereo", 18) == 0) score += 50;
                score = score * 100000 + prio;
                if (score > best) {
                    best = score;
                    snprintf(card, card_cap, "%s", name);
                    snprintf(profile, profile_cap, "%s", prof);
                    snprintf(active, active_cap, "%s", act);
                }
            }
            l = le + 1;
        }
        p = e;
    }
    return best >= 0;
}

static void restore_profile(void);

/* The card audio.output switched (restored at a clean exit), "" none. */
static struct {
    char card[128];
    char old_profile[128];
    char new_profile[128];
} s_card;

static bool list_sinks_pick(char *list, size_t lcap, const char *want, const char *output, char *sink, size_t cap,
                            char *why, size_t why_cap)
{
    char *const argv[] = { "pactl", "list", "sinks", NULL };
    if (run_tool(argv, list, lcap) != 0) {
        snprintf(why, why_cap, "pactl list sinks did not answer (no PulseAudio or pipewire-pulse)");
        return false;
    }
    return sys_linux_pw_pick_sink(list, want, output, sink, cap, why, why_cap);
}

/* The active profile of card from `pactl list cards`, into out. */
static bool card_active_profile(const char *cards, const char *card, char *out, size_t cap)
{
    out[0] = '\0';
    for (const char *p = cards; (p = strstr(p, "Card #")) != NULL;) {
        const char *e = strstr(p + 6, "\nCard #");
        if (e == NULL) e = p + strlen(p);
        char name[128] = "";
        block_value(p, e, "Name", name, sizeof(name));
        if (strcmp(name, card) == 0) return block_value(p, e, "Active Profile", out, cap);
        p = e;
    }
    return false;
}

/* No HDMI sink for the picture's output: switch a card to an available HDMI
 * profile (the analog profile leaves the HDMI sinks out), then pick again.
 * Back to the old profile when no sink came of it. */
static bool switch_card_and_pick(char *list, size_t lcap, const char *want, const char *output, char *sink,
                                 size_t cap, char *why, size_t why_cap)
{
    char *const lc[] = { "pactl", "list", "cards", NULL };
    char card[128], prof[128], old[128];
    if (run_tool(lc, list, lcap) != 0 ||
        !sys_linux_pw_pick_profile(list, output, card, sizeof(card), prof, sizeof(prof), old, sizeof(old))) {
        return false;
    }
    char *const set[] = { "pactl", "set-card-profile", card, prof, NULL };
    char out[256];
    if (run_tool(set, out, sizeof(out)) != 0) {
        fprintf(stderr, "native: audio: card %s: the profile %s was refused (it stays %s)\n", card, prof, old);
        return false;
    }
    fprintf(stderr, "native: audio: card %s: profile %s -> %s (an HDMI sink for %s)\n", card, old, prof, output);
    snprintf(s_card.card, sizeof(s_card.card), "%s", card);
    snprintf(s_card.old_profile, sizeof(s_card.old_profile), "%s", old);
    snprintf(s_card.new_profile, sizeof(s_card.new_profile), "%s", prof);
    /* The sink comes a moment after the profile (the server makes it). */
    for (int i = 0; i < 10; i++) {
        if (list_sinks_pick(list, lcap, want, output, sink, cap, why, why_cap)) return true;
        struct timespec ts = { 0, 100 * 1000000L };
        nanosleep(&ts, NULL);
    }
    restore_profile();
    return false;
}

bool sys_linux_pw_choose_sink(const char *want, const char *output, char *sink, size_t cap, char *why, size_t why_cap)
{
    sink[0] = '\0';
    size_t lcap = 128 * 1024;
    char *list = malloc(lcap);
    if (list == NULL) {
        snprintf(why, why_cap, "no memory");
        return false;
    }
    bool ok = list_sinks_pick(list, lcap, want, output, sink, cap, why, why_cap);
    int out_n = 0;
    if (!ok && strcmp(want, "display") == 0 && output_digital(output, &out_n)) {
        char why2[320];
        snprintf(why2, sizeof(why2), "%s", why);
        ok = switch_card_and_pick(list, lcap, want, output, sink, cap, why, why_cap);
        if (!ok) snprintf(why, why_cap, "%s; no card has an available HDMI profile to switch to", why2);
    }
    free(list);
    if (ok) {
        pthread_mutex_lock(&s_pw.lock);
        snprintf(s_pw.sink, sizeof(s_pw.sink), "%s", sink);
        pthread_mutex_unlock(&s_pw.lock);
    }
    return ok;
}

/* The follower (sys_linux_pw_follow) holds this while it changes sinks and
 * profiles; the exit's restore waits for it. */
static pthread_mutex_t s_apply_lock = PTHREAD_MUTEX_INITIALIZER;

static void restore_profile(void);

void sys_linux_pw_restore_profile(void)
{
    pthread_mutex_lock(&s_apply_lock);
    restore_profile();
    pthread_mutex_unlock(&s_apply_lock);
}

static void restore_profile(void)
{
    if (s_card.card[0] == '\0') return;
    char *list = malloc(128 * 1024);
    if (list == NULL) return;
    char *const lc[] = { "pactl", "list", "cards", NULL };
    char now[128] = "";
    /* Only when it is still ours: a profile chosen since (by the user, in
     * the desktop's settings) stays. */
    if (run_tool(lc, list, 128 * 1024) == 0 && card_active_profile(list, s_card.card, now, sizeof(now)) &&
        strcmp(now, s_card.new_profile) == 0) {
        char *const set[] = { "pactl", "set-card-profile", s_card.card, s_card.old_profile, NULL };
        char out[256];
        bool done = run_tool(set, out, sizeof(out)) == 0;
        fprintf(stderr, "native: audio: card %s: profile %s -> %s%s\n", s_card.card, s_card.new_profile,
                s_card.old_profile, done ? " (as it was)" : " refused");
    } else {
        fprintf(stderr, "native: audio: card %s: the profile is %s now, left as it is\n", s_card.card,
                now[0] != '\0' ? now : "not known");
    }
    free(list);
    s_card.card[0] = '\0';
}

/* ---- audio.output "display" following the picture (hotplug) ---- */

void sys_linux_pw_plan(const char *sinks, const char *cards, const char *output, const char *switched_card,
                       const char *switched_profile, sys_linux_pw_plan_t *p)
{
    memset(p, 0, sizeof(*p));
    int n = 0;
    const char *on = output != NULL && output[0] != '\0' ? output : "no named output";
    if (!output_digital(output, &n)) {
        /* The panel: the default sink, the card back to the profile it had
         * before we switched it (when it still has ours). */
        char now[128] = "";
        if (switched_card != NULL && switched_card[0] != '\0' && cards != NULL &&
            card_active_profile(cards, switched_card, now, sizeof(now)) && switched_profile != NULL &&
            strcmp(now, switched_profile) == 0) {
            p->restore = true;
        }
        snprintf(p->why, sizeof(p->why), "the picture is on %s, not HDMI or DisplayPort: the default sink%s", on,
                 p->restore ? " (the card back to its profile first)" : "");
        return;
    }
    char why[320];
    if (sinks != NULL && sys_linux_pw_pick_sink(sinks, "display", output, p->sink, sizeof(p->sink), why, sizeof(why))) {
        snprintf(p->why, sizeof(p->why), "%s", why);
        return;
    }
    p->sink[0] = '\0';
    if (cards != NULL && sys_linux_pw_pick_profile(cards, output, p->card, sizeof(p->card), p->profile,
                                                   sizeof(p->profile), p->active, sizeof(p->active))) {
        snprintf(p->why, sizeof(p->why), "%s; card %s to %s", why, p->card, p->profile);
        return;
    }
    snprintf(p->why, sizeof(p->why), "%s; no HDMI profile to switch to: the default sink", why);
}

int sys_linux_pw_our_inputs(const char *list, long pid, int *ids, int max)
{
    int n = 0;
    char want[48];
    snprintf(want, sizeof(want), "application.process.id = \"%ld\"", pid);
    for (const char *p = list; (p = strstr(p, "Sink Input #")) != NULL;) {
        int id = atoi(p + 12);
        const char *e = strstr(p + 12, "\nSink Input #");
        if (e == NULL) e = p + strlen(p);
        const char *hit = strstr(p, want);
        if (hit != NULL && hit < e && n < max) ids[n++] = id;
        p = e;
    }
    return n;
}

static struct {
    pthread_mutex_t lock;
    pthread_cond_t cond;
    bool started;
    char want[64];          /* the output the picture is on now */
    char done[64];          /* the one the sound follows */
    bool env_ready;         /* a new PULSE_SINK for the main thread */
    char env_sink[128];
} s_follow = { .lock = PTHREAD_MUTEX_INITIALIZER, .cond = PTHREAD_COND_INITIALIZER };

/* Family mruby's own streams moved to sink ("" the default). The count. */
static int move_ours(const char *sink, char *list, size_t lcap)
{
    char *const ls[] = { "pactl", "list", "sink-inputs", NULL };
    if (run_tool(ls, list, lcap) != 0) return 0;
    int ids[16];
    int n = sys_linux_pw_our_inputs(list, (long)getpid(), ids, 16);
    int moved = 0;
    for (int i = 0; i < n; i++) {
        char id[16], out[128];
        snprintf(id, sizeof(id), "%d", ids[i]);
        char *const mv[] = { "pactl", "move-sink-input", id, (char *)(sink[0] != '\0' ? sink : "@DEFAULT_SINK@"), NULL };
        if (run_tool(mv, out, sizeof(out)) == 0) moved++;
    }
    return moved;
}

static void follow_apply(const char *output)
{
    size_t lcap = 128 * 1024;
    char *sinks = malloc(lcap), *cards = malloc(lcap);
    if (sinks == NULL || cards == NULL) {
        free(sinks);
        free(cards);
        return;
    }
    char *const ls[] = { "pactl", "list", "sinks", NULL };
    char *const lc[] = { "pactl", "list", "cards", NULL };
    if (run_tool(ls, sinks, lcap) != 0) {
        fprintf(stderr, "native: audio: the picture on %s; pactl did not answer, the sound stays\n", output);
        free(sinks);
        free(cards);
        return;
    }
    if (run_tool(lc, cards, lcap) != 0) cards[0] = '\0';
    pthread_mutex_lock(&s_apply_lock);
    sys_linux_pw_plan_t plan;
    sys_linux_pw_plan(sinks, cards, output, s_card.card, s_card.new_profile, &plan);
    /* Off HDMI: the card we switched back (restore_profile does it only
     * while the card still has our profile, and says either way). */
    int digital_n = 0;
    if (!output_digital(output, &digital_n) && s_card.card[0] != '\0') restore_profile();
    char sink[128];
    snprintf(sink, sizeof(sink), "%s", plan.sink);
    if (plan.profile[0] != '\0') {
        char *const set[] = { "pactl", "set-card-profile", plan.card, plan.profile, NULL };
        char out[256], why[320];
        if (run_tool(set, out, sizeof(out)) != 0) {
            fprintf(stderr, "native: audio: card %s: the profile %s was refused (it stays %s)\n", plan.card,
                    plan.profile, plan.active);
        } else {
            fprintf(stderr, "native: audio: card %s: profile %s -> %s (an HDMI sink for %s)\n", plan.card,
                    plan.active, plan.profile, output);
            /* Recorded only when it is not ours already (the first switch
             * keeps the profile from before it). */
            if (s_card.card[0] == '\0' || strcmp(s_card.card, plan.card) != 0) {
                snprintf(s_card.card, sizeof(s_card.card), "%s", plan.card);
                snprintf(s_card.old_profile, sizeof(s_card.old_profile), "%s", plan.active);
            }
            snprintf(s_card.new_profile, sizeof(s_card.new_profile), "%s", plan.profile);
            for (int i = 0; i < 10 && sink[0] == '\0'; i++) {
                if (!list_sinks_pick(sinks, lcap, "display", output, sink, sizeof(sink), why, sizeof(why))) {
                    sink[0] = '\0';
                    struct timespec ts = { 0, 100 * 1000000L };
                    nanosleep(&ts, NULL);
                }
            }
            if (sink[0] != '\0') snprintf(plan.why, sizeof(plan.why), "%s", why);
        }
    }
    pthread_mutex_lock(&s_pw.lock);
    snprintf(s_pw.sink, sizeof(s_pw.sink), "%s", sink);
    /* A sink by name is pactl's (wpctl takes the default or an id). */
    if (sink[0] != '\0' && s_pw.tool == PW_WPCTL) s_pw.tool = PW_PACTL;
    s_pw.read_ms = 0;
    pthread_mutex_unlock(&s_pw.lock);
    int moved = move_ours(sink, sinks, lcap);
    pthread_mutex_unlock(&s_apply_lock);
    fprintf(stderr, "native: audio: the picture on %s: %s%s (%d stream%s of ours moved)\n", output,
            sink[0] != '\0' ? "out of " : "", plan.why, moved, moved == 1 ? "" : "s");
    pthread_mutex_lock(&s_follow.lock);
    snprintf(s_follow.env_sink, sizeof(s_follow.env_sink), "%s", sink);
    s_follow.env_ready = true;
    pthread_mutex_unlock(&s_follow.lock);
    free(sinks);
    free(cards);
}

static void *follower(void *arg)
{
    (void)arg;
    pthread_mutex_lock(&s_follow.lock);
    for (;;) {
        while (strcmp(s_follow.want, s_follow.done) == 0) pthread_cond_wait(&s_follow.cond, &s_follow.lock);
        char output[64];
        snprintf(output, sizeof(output), "%s", s_follow.want);
        pthread_mutex_unlock(&s_follow.lock);
        follow_apply(output);
        pthread_mutex_lock(&s_follow.lock);
        snprintf(s_follow.done, sizeof(s_follow.done), "%s", output);
    }
    return NULL;
}

void sys_linux_pw_follow(const char *first, const char *output)
{
    pthread_mutex_lock(&s_follow.lock);
    if (!s_follow.started) {
        snprintf(s_follow.done, sizeof(s_follow.done), "%s", first != NULL ? first : "");
        pthread_t t;
        if (pthread_create(&t, NULL, follower, NULL) == 0) {
            pthread_detach(t);
            s_follow.started = true;
        }
    }
    snprintf(s_follow.want, sizeof(s_follow.want), "%s", output);
    pthread_cond_signal(&s_follow.cond);
    pthread_mutex_unlock(&s_follow.lock);
}

bool sys_linux_pw_follow_env(char *sink, size_t cap)
{
    pthread_mutex_lock(&s_follow.lock);
    bool ready = s_follow.env_ready;
    if (ready) snprintf(sink, cap, "%s", s_follow.env_sink);
    s_follow.env_ready = false;
    pthread_mutex_unlock(&s_follow.lock);
    return ready;
}
