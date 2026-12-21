/* Stand-in for components/fmrb_msg/fmrb_gfx_msg.h in the host test: only the
   lines a LINES command carries (the real header pulls in the RTOS). run.rb
   checks the numbers against the real header. */
#pragma once
#define FMRB_GFX_LINES_MAX      17
#define FMRB_GFX_LINES_EACH_MAX 15
