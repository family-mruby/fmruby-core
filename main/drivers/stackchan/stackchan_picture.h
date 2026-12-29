#pragma once

/**
 * @file stackchan_picture.h
 * @brief The pictures of the StackChan's POST /image, and the text of
 *        POST /say.
 *
 * sc_picture_look and sc_text_fix are pure C (stackchan_picture.c), tested on
 * the host; the decoding and the font are the board's (stackchan_decode.cpp).
 */

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

#define SC_PICTURE_W    320
#define SC_PICTURE_H    240
#define SC_PICTURE_BODY (256 * 1024)

/** The name the app gives to create_image for the picture that waits. */
#define SC_PICTURE_NAME "@stackchan/picture"

typedef enum { SC_PICTURE_JPEG, SC_PICTURE_PNG } sc_picture_kind_t;

/** @brief What a file is and how large, from its header alone. NULL when it is
 *         one to decode, else what is wrong with it. */
const char *sc_picture_look(const uint8_t *data, size_t len, sc_picture_kind_t *kind, int *w, int *h);

/**
 * @brief The text as it can be drawn: CR LF and CR become LF, a tab a space;
 *        other control characters, joiners and variation selectors are left
 *        out; a character without a glyph becomes U+3013. Room for
 *        SC_TEXT_ROOM(len) bytes is enough.
 * @return the length, -1 when the text is not valid UTF-8.
 */
int sc_text_fix(const char *in, size_t len, char *out, bool (*has_glyph)(uint32_t code));
#define SC_TEXT_ROOM(len) ((len) * 3 / 2 + 1)

/* ---- the board's ---- */

/** @brief Decode a file into the picture that waits for the app, instead of
 *         the one before. NULL when it is there; *status 400 or 503 otherwise. */
const char *stackchan_picture_put(const uint8_t *data, size_t len, int *status);

/** @brief The picture that waits: RGB565, w * h, the caller's to free
 *         (stackchan_picture_free). NULL when there is none. */
uint16_t *stackchan_picture_take(int *w, int *h);

void stackchan_picture_free(uint16_t *pixels);

/** @brief Whether the font of the balloon (efontJA 16) has the character. */
bool stackchan_has_glyph(uint32_t code);

#ifdef __cplusplus
}
#endif
