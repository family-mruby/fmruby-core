/*
 * display_damage.h - a short list of rectangles that changed
 * (doc/reference/partial_present.md; used by the builds with FMRB_PARTIAL_PRESENT)
 *
 * Header only and free of the display's types: render_frame collects what
 * changed since the last frame here, composites only that, and hands each
 * rectangle to the backend.
 */
#pragma once

#include <stdint.h>

#define DAMAGE_MAX 4
/* Two rectangles become one when that adds fewer pixels than another trip
 * through the engines costs (about 0.15 ms a trip against 0.2 us a pixel). */
#define DAMAGE_JOIN_PIXELS 800

typedef struct { int16_t x0, y0, x1, y1; } damage_rect_t;
typedef struct { damage_rect_t r[DAMAGE_MAX]; int n; } damage_list_t;

static inline int32_t damage_area(const damage_rect_t *r)
{
    return (int32_t)(r->x1 - r->x0) * (r->y1 - r->y0);
}

static inline damage_rect_t damage_union(const damage_rect_t *a, const damage_rect_t *b)
{
    damage_rect_t u = *a;
    if (b->x0 < u.x0) u.x0 = b->x0;
    if (b->y0 < u.y0) u.y0 = b->y0;
    if (b->x1 > u.x1) u.x1 = b->x1;
    if (b->y1 > u.y1) u.y1 = b->y1;
    return u;
}

/* Pixels the union has beyond the two apart (negative when they overlap). */
static inline int32_t damage_join_cost(const damage_rect_t *a, const damage_rect_t *b)
{
    damage_rect_t u = damage_union(a, b);
    return damage_area(&u) - damage_area(a) - damage_area(b);
}

/* Add [x0, x1) x [y0, y1); empty ones are ignored. The list never drops
 * anything: past DAMAGE_MAX the two cheapest to join become one. */
static inline void damage_add(damage_list_t *l, int x0, int y0, int x1, int y1)
{
    if (x0 >= x1 || y0 >= y1) return;
    damage_rect_t a = {(int16_t)x0, (int16_t)y0, (int16_t)x1, (int16_t)y1};
    for (;;) {
        /* Join with whatever is near; the result may reach another one. */
        int i = 0;
        while (i < l->n && damage_join_cost(&a, &l->r[i]) >= DAMAGE_JOIN_PIXELS) i++;
        if (i == l->n) {
            if (l->n < DAMAGE_MAX) { l->r[l->n++] = a; return; }
            i = 0;
            for (int k = 1; k < l->n; k++) {
                if (damage_join_cost(&a, &l->r[k]) < damage_join_cost(&a, &l->r[i])) i = k;
            }
        }
        a = damage_union(&a, &l->r[i]);
        l->r[i] = l->r[--l->n];
    }
}
