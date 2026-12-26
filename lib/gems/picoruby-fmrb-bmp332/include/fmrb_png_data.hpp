// The bytes of a PNG file for LovyanGFX's drawPng, safe with a broken file.
//
// A PNG says how long each of its chunks is, and drawPng skips one it does not
// know by that many bytes. lgfx::PointerWrapper, which drawPng(ptr, len) makes
// for itself, takes the number as it is: its position runs past the end (or
// wraps to before the start), and the next read copies from there. A file with
// random bytes after the header crashed the display side that way. Here a skip
// stops at the end, so the next read gets nothing and the decoder gives up.
//
// Both display sides use it (the core's local one and fmruby-graphics-audio).
// Include it after LovyanGFX or M5GFX.
#ifndef FMRB_PNG_DATA_HPP
#define FMRB_PNG_DATA_HPP

#include <stddef.h>
#include <stdint.h>

class FmrbPngData : public lgfx::PointerWrapper {
public:
    FmrbPngData(const uint8_t *buf, size_t len) : lgfx::PointerWrapper(buf, (uint32_t)len) {}

    void skip(int32_t offset) override
    {
        // The decoder's length is unsigned: a negative one here is a huge one
        uint32_t left = _length - _index;
        uint32_t n = (uint32_t)offset;
        _index += n < left ? n : left;
    }
};

#endif // FMRB_PNG_DATA_HPP
