/*
 * Compiles Ruby sources on a small stack, as the firmware does
 * (main/app/fmrb_compile_stack.c), with its strong definitions of the
 * compiler's two weak functions. Built and fed by run.rb.
 *
 *   depth USABLE RESERVE < sources separated by NUL
 *
 * One line for each source: OK or NG, the bytes of stack used, the number of
 * errors, the line of the first one and its message.
 */
#include <stdbool.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <ucontext.h>

#include "mruby_compiler.h"
#include "mrc_ccontext.h"
#include "mrc_diagnostic.h"

#define AREA (8u << 20)
static uint8_t area[AREA] __attribute__((aligned(16)));
static uint8_t *bottom;
static size_t reserve;
static ucontext_t outside, inside;
static void (*job)(void *);
static void *job_arg;

bool pm_stack_low(void)
{
    return (size_t)((uint8_t *)__builtin_frame_address(0) - bottom) < reserve;
}

static void enter(void) { job(job_arg); }

void mrc_run_on_compile_stack(void (*fn)(void *), void *arg)
{
    job = fn;
    job_arg = arg;
    getcontext(&inside);
    inside.uc_stack.ss_sp = area;
    inside.uc_stack.ss_size = AREA;
    inside.uc_link = &outside;
    makecontext(&inside, enter, 0);
    swapcontext(&outside, &inside);
}

static void compile(const uint8_t *source, size_t length)
{
    memset(area, 0xa5, AREA);
    mrc_ccontext *c = mrc_ccontext_new(NULL);
    mrc_ccontext_filename(c, "app.rb");
    c->quiet_errors = TRUE;
    mrc_irep *irep = mrc_load_string_cxt(c, &source, length);
    size_t unused = 0;
    while (unused < AREA && area[unused] == 0xa5) unused++;
    int errors = 0;
    unsigned line = 0;
    const char *message = "";
    for (mrc_diagnostic_list *d = c->diagnostic_list; d; d = d->next) {
        if (d->code != MRC_PARSER_ERROR && d->code != MRC_GENERATOR_ERROR) continue;
        if (errors++ == 0) {
            line = (unsigned)d->line;
            message = d->message;
        }
    }
    printf("%s %zu %d %u %s\n", irep ? "OK" : "NG", (size_t)AREA - unused, errors, line, message);
    if (irep) mrc_irep_free(c, irep);
    mrc_ccontext_free(c);
}

int main(int argc, char **argv)
{
    static uint8_t in[32u << 20];
    if (argc != 3) return 2;
    reserve = (size_t)atoi(argv[2]);
    bottom = area + AREA - (size_t)atoi(argv[1]) - reserve;
    size_t n = fread(in, 1, sizeof in - 1, stdin);
    for (uint8_t *p = in; p < in + n; p += strlen((char *)p) + 1) compile(p, strlen((char *)p));
    return 0;
}
