#pragma once

// Version of the link protocol between fmruby-core and fmruby-graphics-audio
// (fmrb_link_protocol.h and the frames under it). Both sides compare it in
// the version handshake and refuse to pair on a mismatch, so bump it when a
// command or a struct changes in a way an older peer would misread.
//
//  10  SET_SPRITE_Z (0x45): a sprite instance's z after it was placed
//   9  sprites: SET_SPRITE_SOURCE (0x44), 16 frame slots in
//      CREATE_SPRITE_INSTANCE, and INIT_DISPLAY's flags (the Modern limits)
//   8  SET_SPRITE_IMAGE_TARGET names its canvas (the target is per canvas)
//      and SET_SPRITE_IMAGE_TRANSPARENT (0x43)
//   7  pictures: DRAW_TILE_SCALED (0x8E), SPRITE_IMAGE_DATA (0x42), and a
//      PNG's transparent pixels read into a sprite image as 0x01
//   6  mute and volume at the last output stage (SET_MAIN_VOLUME and the
//      per-APU mute/volume)
//   5  SET_SPRITE_CLIP (0x58)
#define FMRB_LINK_VERSION 10
