// Machine code for an app's marked methods (doc/pico_aot): <name>.paot beside
// <name>.app.rb, made on the PC by lib/gems/mruby-pico-aot/tools/paotblob.
// Only in a P4 build made with FMRB_PICO_AOT=1.
#pragma once

#ifdef FMRB_PICO_AOT

#include <stddef.h>
#include <mruby.h>
#include "fmrb_app.h"

// The app's file as it is about to be compiled: a .paot made from other text
// is not used.
void fmrb_app_native_note_source(fmrb_app_task_context_t *ctx, const char *src, size_t len);

// The file's classes exist (FmrbApp#_init, the app's first instance): put the
// machine code in, when there is some for this very file.
void fmrb_app_native_attach(fmrb_app_task_context_t *ctx, mrb_state *mrb);

#endif
