#pragma once

/**
 * @file stackchan_jpeg.h
 * @brief A small JPEG encoder for the camera's picture: baseline, 4:2:2, the
 *        standard Huffman tables (ITU-T T.81 Annex K). The S3 has no JPEG
 *        hardware.
 *
 * Pure C: tested on the host (rake stackchan:test).
 */

#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** Its working memory (3.5 KB), the caller's; nothing in it is kept. */
typedef struct {
    float    q[2][64];            /**< luma, chroma: 1 / divisor, in the block's order */
    uint16_t code[2][2][256];     /**< [luma, chroma][DC, AC] */
    uint8_t  size[2][2][256];
    uint8_t *out;
    size_t   len, cap;
    uint32_t bits;
    int      nbits;
    int      dc[3];
} sc_jpeg_t;

/**
 * @brief Encode a picture of Y0 Cb Y1 Cr bytes; w a multiple of 16, h of 8.
 *        quality 1-100. The length, 0 when it does not fit in cap.
 */
size_t sc_jpeg_yuyv(sc_jpeg_t *j, const uint8_t *yuyv, int w, int h, int quality, uint8_t *out, size_t cap);

#ifdef __cplusplus
}
#endif
