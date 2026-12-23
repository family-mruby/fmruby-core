/* paotc --consts: the constants of other classes and files from a text, looked
 * up as src/paot_const.c does in a running mruby. tools/paotconsts writes it:
 *
 *   class Game::Ship < Base, Kernel      its ancestors in order; module M the same
 *   Game::Ship::MAX = 12
 *   Game::TABLE = [1, 2.5, -3]
 *   Game::NAME = ?                       neither a number nor an array of them
 */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "paot.h"

typedef struct { char *name, *text; bool is_class; } const_line;
typedef struct { const_line *v; int n; paot_number *array; } const_text;

static const const_line *line_named(const const_text *t, const char *owner, const char *name, size_t n, bool is_class)
{
    char full[512];
    if (!strcmp(owner, "Object")) snprintf(full, sizeof full, "%.*s", (int)n, name);
    else snprintf(full, sizeof full, "%s::%.*s", owner, (int)n, name);
    for (int i = 0; i < t->n; i++)
        if (t->v[i].is_class == is_class && !strcmp(t->v[i].name, full)) return &t->v[i];
    return NULL;
}

/* In one table: a value, or a class */
static const const_line *in_table(const const_text *t, const char *owner, const char *name, size_t n)
{
    const const_line *l = line_named(t, owner, name, n, false);
    return l ? l : line_named(t, owner, name, n, true);
}

static const const_line *in_ancestors(const const_text *t, const const_line *k, const char *name, size_t n, bool object)
{
    char list[2048], *save = NULL;
    snprintf(list, sizeof list, "%s", k->text);
    for (char *a = strtok_r(list, ", ", &save); a; a = strtok_r(NULL, ", ", &save)) {
        if (!object && !strcmp(a, "Object")) return NULL;
        const const_line *l = in_table(t, a, name, n);
        if (l) return l;
    }
    return NULL;
}

static bool number(const char **p, paot_number *out)
{
    char *end, *whole;
    double f = strtod(*p, &end);
    int64_t i = strtoll(*p, &whole, 10);
    if (end == *p) return false;
    out->is_float = whole != end;
    out->i = out->is_float ? 0 : i;
    out->f = out->is_float ? f : 0;
    *p = end;
    return true;
}

static paot_const_status text_find(void *ud, const char *const *scopes, int32_t n, const char *path, paot_const_value *out)
{
    const_text *t = ud;
    const const_line *l = NULL, *inner = NULL;
    size_t k;
    if (path[0] == ':') {
        l = line_named(t, "Object", "Object", 6, true);
        path += 2;
    } else {
        k = strcspn(path, ":");
        for (int32_t i = 0; i < n && !l; i++) {
            const const_line *c = line_named(t, "Object", scopes[i], strlen(scopes[i]), true);
            if (!c) return PAOT_CONST_NO_CLASS;
            if (i == 0) inner = c;
            l = in_table(t, scopes[i], path, k);
        }
        if (!l) l = in_ancestors(t, inner, path, k, true);
        if (!l) l = in_table(t, "Object", path, k);      /* a module; a class has been there */
        path += path[k] ? k + 2 : k;
    }
    while (l && *path) {
        if (!l->is_class) return PAOT_CONST_OTHER;
        const const_line *c = l;
        k = strcspn(path, ":");
        l = in_table(t, c->name, path, k);
        if (!l) l = in_ancestors(t, c, path, k, false);
        path += path[k] ? k + 2 : k;
    }
    if (!l) return PAOT_CONST_NONE;
    if (l->is_class) return PAOT_CONST_OTHER;
    const char *p = l->text;
    if (*p != '[') return number(&p, &out->v) ? PAOT_CONST_OK : PAOT_CONST_OTHER;
    free(t->array);
    t->array = calloc(strlen(p), sizeof *t->array);
    while (t->array && *p++ != ']' && number(&p, &t->array[out->n])) out->n++;
    out->array = t->array;
    return t->array ? PAOT_CONST_OK : PAOT_CONST_OTHER;
}

static bool text_at(void *ud, const void *array, int32_t i, paot_number *out)
{
    (void)ud;
    *out = ((const paot_number *)array)[i];
    return true;
}

/* Takes text apart in place; it stays in use */
static bool text_consts(char *text, paot_consts *out)
{
    static const_text t;
    int lines = 1;
    for (char *p = text; *p; p++) lines += *p == '\n';
    t.v = calloc((size_t)lines + 1, sizeof *t.v);
    if (!t.v) return false;
    t.v[t.n++] = (const_line){ "Object", "Kernel, BasicObject", true };
    char *save = NULL;
    for (char *l = strtok_r(text, "\n", &save); l; l = strtok_r(NULL, "\n", &save)) {
        bool k = !strncmp(l, "class ", 6), m = !strncmp(l, "module ", 7);
        char *name = l + (k ? 6 : m ? 7 : 0), *sep = strstr(name, k || m ? " < " : " = ");
        if (sep) *sep = 0;
        else if (!k && !m) return false;
        t.v[t.n++] = (const_line){ name, sep ? sep + 3 : "", k || m };
    }
    *out = (paot_consts){ .find = text_find, .at = text_at, .ud = &t, .ran = true };
    return true;
}
