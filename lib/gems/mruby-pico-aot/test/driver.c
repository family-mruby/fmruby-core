/*
 * Runs compiled methods on cases read from a text file, as the mruby binding
 * will (the steps at the top of paot_rt.h), and prints each outcome in the
 * form test/prelude.rb prints Ruby's.
 *
 *   case ID CLASS METHOD       starts one
 *   obj A|S N value ...        an array (values) or a String (bytes)
 *   freeze self|K              the object, or obj number K
 *   arg V  /  iv @name V       V: i123 f0x1p0 T F N, xBITS (a double), or oK for
 *                              obj number K
 *   stop MS                    the stop flag goes up after MS milliseconds
 *   run
 */
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/time.h>

#include "paot_rt.h"

#ifdef PAOT_DRIVER_IMAGE         /* machine code from a file: test/board_run.c */
extern const paot_unit_desc *paot_image(const char *path);
extern int32_t paot_enter(paot_entry f, paot_ctx *c, const paot_slot *args);
static const paot_unit_desc *image;
#define paot_unit (*image)
#define ENTER(f, c, a) paot_enter(f, c, a)
#else
extern const paot_unit_desc paot_unit;
#define ENTER(f, c, a) (f)(c, a)
#endif

typedef struct {
    int is_str, frozen, len;
    paot_val *v;
    uint8_t *s;
} obj;

typedef struct { paot_val v; int obj; } value;       /* obj >= 0: an object */

#define MAX 64
static obj objs[MAX];
static value args[MAX], ivs[MAX];
static char ivname[MAX][64];
static int nobj, narg, niv, self_frozen;
#ifdef __XTENSA__                /* set by an interrupt: test/board_xtensa.S */
extern struct { volatile uint8_t up; uint32_t kept; } paot_stop;
#define raised paot_stop.up
#else
static volatile uint8_t raised;
#endif
static int nan_bits;             /* the last argument is "bits": show those of a NaN */

__attribute__((unused)) static void raise_stop(int sig)
{
    (void)sig;
    raised = 1;
}

static value parse(const char *t)
{
    value x;
    memset(&x, 0, sizeof x);
    x.obj = -1;
    switch (t[0]) {
    case 'i': x.v.tt = PAOT_TT_INTEGER; x.v.v.i = strtoll(t + 1, NULL, 10); break;
    case 'f': x.v.tt = PAOT_TT_FLOAT; x.v.v.f = strtod(t + 1, NULL); break;
    case 'x': x.v.tt = PAOT_TT_FLOAT; x.v.v.i = (int64_t)strtoull(t + 1, NULL, 16); break;
    case 'T': x.v.tt = PAOT_TT_TRUE; x.v.v.i = 1; break;
    case 'F': x.v.tt = PAOT_TT_FALSE; x.v.v.i = 1; break;
    case 'o': x.obj = atoi(t + 1); x.v.tt = 99; break;
    default: break;
    }
    return x;
}

static void show_float(double d)
{
    if (isnan(d)) {
        union { double d; uint64_t u; } b = { d };
        printf("fnan");
        if (nan_bits) printf(":%08lx%08lx", (unsigned long)(b.u >> 32), (unsigned long)(b.u & 0xffffffff));
        return;
    }
    if (isinf(d)) { printf(d > 0 ? "finf" : "f-inf"); return; }
    if (d == 0) { printf(signbit(d) ? "f-0" : "f0"); return; }
    int e;
    double m = frexp(d, &e);
    printf("f%lldp%d", (long long)ldexp(m, 53), e - 53);
}

static void show(const paot_val *v)
{
    switch (v->tt) {
    case PAOT_TT_INTEGER: printf("i%lld", (long long)v->v.i); break;
    case PAOT_TT_FLOAT: show_float(v->v.f); break;
    case PAOT_TT_TRUE: printf("T"); break;
    case PAOT_TT_FALSE: printf(v->v.i ? "F" : "N"); break;
    default: printf("o"); break;
    }
}

static void show_state(void)
{
    printf(" |");
    for (int i = 0; i < niv; i++) {
        printf(" ");
        show(&ivs[i].v);
    }
    printf(" |");
    for (int i = 0; i < nobj; i++) {
        printf(" [");
        for (int j = 0; j < objs[i].len; j++) {
            if (j) printf(",");
            if (objs[i].is_str) printf("%d", objs[i].s[j]);
            else show(&objs[i].v[j]);
        }
        printf("]");
    }
}

/* 0, or the outcome is printed */
static int prepare(paot_slot *s, value *x, int type, int use, const char *name)
{
    if (type >= PAOT_AI32) {
        obj *o = x->obj >= 0 ? &objs[x->obj] : NULL;
        if (!o || o->is_str != (type == PAOT_STR)) {
            printf("err TypeError 0 0 %s", name);
            return 1;
        }
        if ((use & PAOT_V_WRITE) && o->frozen) {
            printf("err FrozenError 0 0 %s", name);
            return 1;
        }
        s->b.p = o->is_str ? (void *)o->s : (void *)o->v;
        s->b.len = o->len;
        return 0;
    }
    paot_err e = paot_load(s, &x->v, (paot_type)type);
    if (!e) return 0;
    printf("err %s 0 %lld %s", paot_error_class(e), (long long)s->i, name);
    return 1;
}

static const paot_method_desc *find(const char *cls, const char *name, const paot_class_desc **k)
{
    for (int i = 0; i < paot_unit.nclasses; i++) {
        *k = &paot_unit.classes[i];
        if (strcmp((*k)->name, cls)) continue;
        for (int j = 0; j < (*k)->nmethods; j++)
            if (!strcmp((*k)->methods[j].name, name)) return &(*k)->methods[j];
    }
    return NULL;
}

static void run(const char *id, const char *cls, const char *name)
{
    const paot_class_desc *k;
    const paot_method_desc *m = find(cls, name, &k);
    printf("%s ", id);
    if (!m) {
        printf("missing\n");
        return;
    }
    paot_slot *a = calloc((size_t)narg + 1, sizeof *a);
    paot_slot *slots = calloc((size_t)k->nivars + 1, sizeof *slots), *old = calloc((size_t)k->nivars + 1, sizeof *old);
    int *from = calloc((size_t)k->nivars + 1, sizeof *from);
    value nil = parse("N");
    int bad = narg != m->nparams, writes = 0;
    if (bad) printf("err ArgumentError 0 0 ");
    for (int i = 0; i < k->nivars && !bad; i++) {
        from[i] = -1;
        if (!m->ivar_use[i]) continue;
        for (int j = 0; j < niv; j++) if (!strcmp(ivname[j], k->ivars[i].name)) from[i] = j;
        bad = prepare(&slots[i], from[i] < 0 ? &nil : &ivs[from[i]], k->ivars[i].type, m->ivar_use[i], k->ivars[i].name);
        writes |= k->ivars[i].type < PAOT_AI32 && (m->ivar_use[i] & PAOT_V_WRITE);
    }
    for (int i = 0; i < narg && !bad; i++)
        bad = prepare(&a[i], &args[i], m->params[i].type, m->params[i].use, m->params[i].name);
    if (!bad && writes && self_frozen) {
        printf("err FrozenError 0 0 self");
        bad = 1;
    }
    if (!bad) {
        memcpy(old, slots, ((size_t)k->nivars + 1) * sizeof *old);
        paot_ctx c;
        memset(&c, 0, sizeof c);
        c.stop = &raised;
        c.fns = paot_functions();
        c.iv = slots;
        int32_t e = ENTER(m->entry, &c, a);
        if (e == PAOT_DONE) {
            paot_val r;
            paot_store(&r, &c.ret, (paot_type)m->ret);
            printf("ok ");
            if (m->ret >= PAOT_AI32 && m->ret != PAOT_VOID)
                printf("o%d", c.ret.i >= 0 ? args[c.ret.i].obj : ivs[from[-1 - c.ret.i]].obj);
            else show(&r);
            for (int i = 0; i < k->nivars; i++)
                if (from[i] >= 0 && k->ivars[i].type < PAOT_AI32 && (m->ivar_use[i] & PAOT_V_WRITE) &&
                    !paot_slot_same(&old[i], &slots[i], (paot_type)k->ivars[i].type))
                    paot_store(&ivs[from[i]].v, &slots[i], (paot_type)k->ivars[i].type);
        } else if (e == PAOT_STOPPED) {
            printf("stopped");
        } else {
            const paot_site *s = &paot_unit.sites[e];
            char text[200];
            paot_message(&paot_unit, e, &c, text, sizeof text);
            printf("err %s %d %lld %s", paot_error_class((paot_err)s->err), (int)s->line,
                   s->err == PAOT_E_WIDE || s->err == PAOT_E_ZERO || s->err >= PAOT_E_NAN ? 0LL : (long long)c.value, text);
        }
    }
    show_state();
    printf("\n");
    free(a);
    free(slots);
    free(old);
    free(from);
}

int main(int argc, char **argv)
{
    FILE *f = argc > 1 ? fopen(argv[1], "r") : NULL;
    if (!f) return 2;
    nan_bits = !strcmp(argv[argc - 1], "bits");
#ifdef PAOT_DRIVER_IMAGE
    image = argc > 2 ? paot_image(argv[2]) : NULL;
    if (!image) return 3;
#endif
    static char line[1 << 20];
    static char id[64], cls[128], name[128];
    signal(SIGALRM, raise_stop);
    while (fgets(line, sizeof line, f)) {
        char *t = strtok(line, " \n");
        if (!t) continue;
        if (!strcmp(t, "case")) {
            snprintf(id, sizeof id, "%s", strtok(NULL, " \n"));
            snprintf(cls, sizeof cls, "%s", strtok(NULL, " \n"));
            snprintf(name, sizeof name, "%s", strtok(NULL, " \n"));
            nobj = narg = niv = self_frozen = 0;
            raised = 0;
        } else if (!strcmp(t, "obj")) {
            obj *o = &objs[nobj++];
            memset(o, 0, sizeof *o);
            o->is_str = strtok(NULL, " \n")[0] == 'S';
            o->len = atoi(strtok(NULL, " \n"));
            /* exact sizes, so that ASan sees a step outside */
            if (o->is_str) o->s = malloc((size_t)o->len + !o->len);
            else o->v = malloc(((size_t)o->len + !o->len) * sizeof *o->v);
            for (int i = 0; i < o->len; i++) {
                char *v = strtok(NULL, " \n");
                if (o->is_str) o->s[i] = (uint8_t)atoi(v);
                else o->v[i] = parse(v).v;
            }
        } else if (!strcmp(t, "freeze")) {
            char *v = strtok(NULL, " \n");
            if (!strcmp(v, "self")) self_frozen = 1;
            else objs[atoi(v)].frozen = 1;
        } else if (!strcmp(t, "arg")) {
            args[narg++] = parse(strtok(NULL, " \n"));
        } else if (!strcmp(t, "iv")) {
            snprintf(ivname[niv], sizeof ivname[0], "%s", strtok(NULL, " \n"));
            ivs[niv++] = parse(strtok(NULL, " \n"));
        } else if (!strcmp(t, "stop")) {
            int ms = atoi(strtok(NULL, " \n"));
            struct itimerval it = { { 0, 0 }, { ms / 1000, ms % 1000 * 1000 } };
            if (ms) setitimer(ITIMER_REAL, &it, NULL);
            else raised = 1;
        } else if (!strcmp(t, "run")) {
            run(id, cls, name);
            for (int i = 0; i < nobj; i++) {
                free(objs[i].v);
                free(objs[i].s);
            }
        }
    }
    fclose(f);
    return 0;
}
