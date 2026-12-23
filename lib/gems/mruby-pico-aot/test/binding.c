/*
 * A host mruby with the binding: runs binding_test.rb after giving it T.
 *   T.attach                 paot_attach of the unit linked in; how many
 *   T.load(blob, source)     paot_load_blob; how many, or the error's text
 *   T.stop = n               the stop flag: 0, 1, or up in n milliseconds
 *   T.logs                   the lines logged since the last call
 */
#include <signal.h>
#include <stdio.h>
#include <string.h>
#include <sys/mman.h>
#include <sys/time.h>
#include <time.h>

#include <mruby.h>
#include <mruby/array.h>
#include <mruby/compile.h>
#include <mruby/string.h>

#include "paot_bind.h"

extern const paot_unit_desc paot_unit;

static volatile uint8_t stop;
static char logs[8192];

static void raise_stop(int sig)
{
    (void)sig;
    stop = 1;
}

static void log_line(const char *line)
{
    size_t n = strlen(logs);
    snprintf(logs + n, sizeof logs - n, "%s\n", line);
}

static int64_t now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}

/* As on a CPU with two buses: the code is written at one address and runs at
 * another. Only the second can run it. */
static void *runs;

static void *code_runs_at(void *p, size_t n)
{
    (void)p;
    runs = mmap(NULL, n, PROT_READ | PROT_WRITE | PROT_EXEC, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    return runs == MAP_FAILED ? NULL : runs;
}

static bool code_ready(void *p, size_t n)
{
    memcpy(runs, p, n);
    return true;
}

static const paot_port port = {
    .stop = &stop, .log = log_line, .now_us = now_us, .code_align = 4096,
    .code_runs_at = code_runs_at, .code_ready = code_ready
};

static mrb_value t_attach(mrb_state *mrb, mrb_value self)
{
    (void)self;
    return mrb_int_value(mrb, paot_attach(mrb, &paot_unit, &port));
}

static mrb_value t_load(mrb_state *mrb, mrb_value self)
{
    (void)self;
    char *b, *s;
    mrb_int bn, sn;
    mrb_get_args(mrb, "ss", &b, &bn, &s, &sn);
    int n = 0;
    paot_blob_error e = paot_load_blob(mrb, b, (size_t)bn, paot_hash(PAOT_HASH_INIT, s, (size_t)sn), (uint32_t)sn, &port, &n);
    return e ? mrb_str_new_cstr(mrb, paot_blob_error_text(e)) : mrb_int_value(mrb, n);
}

static mrb_value t_stop(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_int ms;
    mrb_get_args(mrb, "i", &ms);
    struct itimerval it = { { 0, 0 }, { 0, ms * 1000 } };
    if (ms > 1) setitimer(ITIMER_REAL, &it, NULL);
    else stop = (uint8_t)ms;
    return mrb_nil_value();
}

static mrb_value t_logs(mrb_state *mrb, mrb_value self)
{
    (void)self;
    mrb_value r = mrb_str_new_cstr(mrb, logs);
    logs[0] = 0;
    return r;
}

static mrb_value t_say(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *s;
    mrb_get_args(mrb, "z", &s);
    puts(s);
    return mrb_nil_value();
}

static mrb_value t_read(mrb_state *mrb, mrb_value self)
{
    (void)self;
    const char *path;
    mrb_get_args(mrb, "z", &path);
    FILE *f = fopen(path, "rb");
    if (!f) return mrb_nil_value();
    static char b[1 << 18];
    size_t n = fread(b, 1, sizeof b, f);
    fclose(f);
    return mrb_str_new(mrb, b, (mrb_int)n);
}

int main(int argc, char **argv)
{
    signal(SIGALRM, raise_stop);
    int status = 0;
    mrb_state *mrb = mrb_open();
    struct RClass *t = mrb_define_module(mrb, "T");
    mrb_define_module_function(mrb, t, "attach", t_attach, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, t, "load", t_load, MRB_ARGS_REQ(2));
    mrb_define_module_function(mrb, t, "stop=", t_stop, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "logs", t_logs, MRB_ARGS_NONE());
    mrb_define_module_function(mrb, t, "say", t_say, MRB_ARGS_REQ(1));
    mrb_define_module_function(mrb, t, "read", t_read, MRB_ARGS_REQ(1));
    for (int i = 1; i < argc && !mrb->exc; i++) {
        FILE *f = fopen(argv[i], "r");
        if (!f) return 2;
        mrb_ccontext *c = mrb_ccontext_new(mrb);
        mrb_ccontext_filename(mrb, c, argv[i]);
        mrb_load_file_cxt(mrb, f, c);
        mrb_ccontext_free(mrb, c);
        fclose(f);
    }
    if (mrb->exc) {
        mrb_print_error(mrb);
        status = 1;
    }
    mrb_close(mrb);
    return status;
}
