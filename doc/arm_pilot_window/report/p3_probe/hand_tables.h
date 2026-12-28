/* The constants of solids.rb, for hand_checked.c and hand_packed.c. */
#ifndef HAND_TABLES_H
#define HAND_TABLES_H

#include <stdint.h>

enum { BOX = 0, POST = 1, BALL = 2 };

#define GRIP_OUT 34.0f
#define GRIP_C (-0.008203581187197832f)
#define GRIP_S 0.9999663500616933f

/* A joint in the link before it: its place, then its axes x, y, z. */
static const float PLACES[72] = {
    0.0f, 0.0f, 157.56f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
    0.0f, 0.0f, -1.0f, 0.0f, 0.0f, -1.0f, 1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f,
    -110.4f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f,
    -96.0f, 0.0f, 64.62f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, 1.0f,
    0.0f, -73.18f, 0.0f, 0.0f, 0.0f, 1.0f, -1.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f,
    0.0f, 45.6f, 0.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.0f, -1.0f, 0.0f, 1.0f, 0.0f
};
/* The first eight parts: the frame they are in, and their middle there. */
static const int32_t FRAMES[8] = { 0, 1, 2, 3, 4, 5, 6, 7 };
static const float MIDDLES[24] = {
    0.0f, 0.0f, 55.0f, 0.0f, 0.0f, -21.0f, -54.0f, 0.0f, 57.5f, -47.0f, 0.0f, 6.5f,
    0.0f, -8.5f, -7.3f, 0.0f, 6.5f, -9.5f, 0.0f, 0.0f, -3.0f, 0.0f, -1.2f, 12.3f
};
/* Corners of a post, and of its sides' middles. */
static const float RIM_X[8] = { 0.9238795f, 0.3826834f, -0.3826834f, -0.9238795f,
                                -0.9238795f, -0.3826834f, 0.3826834f, 0.9238795f };
static const float RIM_Y[8] = { 0.3826834f, 0.9238795f, 0.9238795f, 0.3826834f,
                                -0.3826834f, -0.9238795f, -0.9238795f, -0.3826834f };
static const float SIDE_X[8] = { 1.0f, 0.7071068f, 0.0f, -0.7071068f, -1.0f, -0.7071068f, 0.0f, 0.7071068f };
static const float SIDE_Y[8] = { 0.0f, 0.7071068f, 1.0f, 0.7071068f, 0.0f, -0.7071068f, -1.0f, -0.7071068f };
/* The corners of a box round each face, +x -x +y -y +z -z. */
static const int32_t FACES[24] = { 1, 3, 7, 5, 0, 4, 6, 2, 2, 6, 7, 3, 0, 1, 5, 4, 4, 5, 7, 6, 0, 2, 3, 1 };

/* Microseconds, for the times of a call. */
#ifdef ESP_PLATFORM
#include "esp_timer.h"
static inline int64_t now_us(void) { return esp_timer_get_time(); }
#else
#include <time.h>
static inline int64_t now_us(void)
{
    struct timespec t;
    clock_gettime(CLOCK_MONOTONIC, &t);
    return (int64_t)t.tv_sec * 1000000 + t.tv_nsec / 1000;
}
#endif

#endif
