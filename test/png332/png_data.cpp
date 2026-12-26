// Host test of FmrbPngData (fmrb_png_data.hpp) with LovyanGFX's own
// PointerWrapper: a skip past the end of a broken PNG stops at the end, and
// drawPng's decoder then gives up instead of reading what lies beyond.
#include <cstdio>
#include <cstdint>
#include <cstring>
#include <vector>
#include "lgfx/v1/misc/DataWrapper.hpp"
#include "fmrb_png_data.hpp"
extern "C" {
#include "lgfx/utility/lgfx_pngle.h"
}

static int failed = 0;
#define CHECK(c) do { if (!(c)) { printf("FAIL %s:%d %s\n", __FILE__, __LINE__, #c); failed++; } } while (0)

// As LGFXBase's image_decoder_t::read_data
static uint32_t read_data(void *user, uint8_t *buf, uint32_t len)
{
    auto data = (lgfx::DataWrapper *)user;
    if (buf) return data->read(buf, len);
    data->skip((int32_t)len);
    return len;
}

static void draw(void *, uint32_t, uint32_t, uint_fast8_t, size_t, const uint8_t *) {}

static int decode(const std::vector<uint8_t> &png)
{
    FmrbPngData data(png.data(), png.size());
    pngle_t *p = lgfx_pngle_new();
    int r = lgfx_pngle_prepare(p, read_data, &data);
    if (r >= 0) r = lgfx_pngle_decomp(p, draw);
    lgfx_pngle_destroy(p);
    return r;
}

int main()
{
    static const uint8_t bytes[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    uint8_t b[8];
    FmrbPngData d(bytes, sizeof(bytes));
    d.skip(2);
    CHECK(d.read(b, 2) == 2 && b[0] == 3 && b[1] == 4);
    d.skip(100);
    CHECK(d.tell() == 8 && d.read(b, 4) == 0);
    FmrbPngData neg(bytes, sizeof(bytes));
    neg.skip(4);
    neg.skip((int32_t)0xF0000000u);
    CHECK(neg.tell() == 8 && neg.read(b, 4) == 0);

    // A good header, then a chunk the decoder does not know with a length far
    // past the end, one under and one over the sign bit
    static const uint8_t head[] = {
        0x89, 'P', 'N', 'G', '\r', '\n', 0x1A, '\n', 0, 0, 0, 13, 'I', 'H', 'D', 'R',
        0, 0, 0, 8, 0, 0, 0, 8, 8, 6, 0, 0, 0, 0, 0, 0, 0};
    static const uint32_t lens[] = {100, 0x7FFFFFF0u, 0x80000000u, 0xFFFFFFF0u};
    for (uint32_t len : lens) {
        std::vector<uint8_t> png(head, head + sizeof(head));
        for (int s = 24; s >= 0; s -= 8) png.push_back((uint8_t)(len >> s));
        for (char c : {'z', 'z', 'z', 'z'}) png.push_back((uint8_t)c);
        png.insert(png.end(), 40, 0x55);
        CHECK(decode(png) < 0);
    }
    if (!failed) printf("png_data: ok\n");
    return failed ? 1 : 0;
}
