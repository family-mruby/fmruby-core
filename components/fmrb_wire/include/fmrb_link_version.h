#pragma once

// Version of the link protocol between fmruby-core and fmruby-graphics-audio
// (fmrb_link_protocol.h and the frames under it). Both sides compare it in
// the version handshake and refuse to pair on a mismatch.
//
// It goes up once per release: when a command or a struct changes in a way
// an older peer would misread, raise it by one if it still has the value of
// the last release tag, and otherwise add the change to the line of the
// number already raised (`git show <tag>:components/fmrb_wire/include/
// fmrb_link_version.h` tells which).
//
//   11 FILL_TRIANGLES (0x6A): many filled triangles in one message
//   10 DRAW_LINES (0x69): many lines in one message; x and y of DRAW_PIXEL,
//      DRAW_LINE, the rects and BLEND_RECT are signed (they were read as
//      unsigned, so a shape that started off the canvas was drawn wrong);
//      the display side reports how many PUSH_CANVAS it has handled
//      (RESPONSE_MSG_PRESENTS, and seq of the frames it sends on the UART)
//   9  sprites: SET_SPRITE_SOURCE (0x44), SET_SPRITE_Z (0x45), 16 frame
//      slots in CREATE_SPRITE_INSTANCE, and INIT_DISPLAY's flags (the Modern
//      limits)
//   8  SET_SPRITE_IMAGE_TARGET names its canvas (the target is per canvas)
//      and SET_SPRITE_IMAGE_TRANSPARENT (0x43)
//   7  pictures: DRAW_TILE_SCALED (0x8E), SPRITE_IMAGE_DATA (0x42), and a
//      PNG's transparent pixels read into a sprite image as 0x01
//   6  mute and volume at the last output stage (SET_MAIN_VOLUME and the
//      per-APU mute/volume)
//   5  SET_SPRITE_CLIP (0x58)
#define FMRB_LINK_VERSION 11
