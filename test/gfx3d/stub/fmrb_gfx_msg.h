/* Stand-in for components/fmrb_msg/fmrb_gfx_msg.h in the host test: only the
   lines and triangles a command carries (the real header pulls in the RTOS). run.rb
   checks the numbers against the real header. */
#pragma once
#define FMRB_GFX_LINES_MAX      17
#define FMRB_GFX_LINES_EACH_MAX 15
#define FMRB_GFX_TRIANGLES_MAX      11
#define FMRB_GFX_TRIANGLES_EACH_MAX 10
