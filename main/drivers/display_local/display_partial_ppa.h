/*
 * display_partial_ppa.h - part of the frame onto a panel buffer, with the
 * pixels a scale-out of the whole frame gives (doc/reference/partial_present.md;
 * only in builds with FMRB_PARTIAL_PRESENT)
 *
 * The panel buffer is described by its caller, so one code serves the
 * unrotated RGB888 panel (NARYA v4) and the RGB565 one turned 90 degrees
 * (Tab5), and the check can run either shape on a buffer aside.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>
#include "driver/ppa.h"

typedef struct {
    void  *fb;      /* cache line aligned, in PSRAM */
    size_t bytes;
    int    w, h;    /* native */
    int    bpp;     /* 3: RGB888, 2: RGB565 */
    bool   rot90;   /* the landscape picture is turned onto a portrait buffer */
} partial_panel_t;

typedef struct { int x, y, w, h; } partial_rect_t;

/* PARTIAL_EXACT is the product's; the others are for the check. */
typedef enum {
    PARTIAL_DIRECT = 1,   /* straight onto the panel, rim left wrong */
    PARTIAL_EXACT  = 2,   /* by way of a buffer aside: never a wrong pixel */
    PARTIAL_MENDED = 3,   /* straight onto the panel, then the rim mended */
} partial_way_t;

/* Where the (x, y, w, h) pixels of a fb_w x fb_h frame are on the panel. */
partial_rect_t partial_ppa_map(const partial_panel_t *p, int fb_w, int fb_h,
                               int x, int y, int w, int h);

/* Scale a block of the frame straight to its place on the panel. */
bool partial_ppa_scale(const partial_panel_t *p, ppa_client_handle_t srm,
                       const void *fb, int fb_w, int fb_h, int x, int y, int w, int h);

/* The frame changed inside (x, y, w, h) only: bring the panel up to date.
 * Takes the 1 MB buffer aside the first time. Display task only. */
bool partial_ppa_put(const partial_panel_t *p, ppa_client_handle_t srm,
                     const void *fb, int fb_w, int fb_h, int x, int y, int w, int h,
                     partial_way_t way);
