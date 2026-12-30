// Machine code for an app's marked methods ("# @native", doc/pico_aot), made on
// the board each time the app starts. Only in a P4 build made with
// FMRB_PICO_AOT=1; with 2, a <name>.paot beside <name>.app.rb, made on the PC
// by lib/gems/mruby-pico-aot/tools/paotblob, is used instead when it is there.
#pragma once

#ifdef FMRB_PICO_AOT

#include <stddef.h>
#include <mruby.h>
#include "fmrb_app.h"

// The app's file as written, before mruby compiles it. Makes the machine code
// when there is a mark in it, on the shared compile stack, and says in the log
// what it made and what stays Ruby. Whatever goes wrong, the app runs in Ruby.
// From here on the same is done with every .rb the app requires, when it has
// run and before require returns. ctx->mrb is open and nothing has run in it.
void fmrb_app_native_make(fmrb_app_task_context_t *ctx, const char *src, size_t len);

// Wrap Sandbox#close, to learn of the files the app requires. The function
// above does it; a VM that is set up for checkpoints needs it earlier, before
// its baseline is taken. A second call does nothing.
void fmrb_app_native_watch_requires(fmrb_app_task_context_t *ctx);

// The file's classes exist (FmrbApp#_init, the app's first instance): put the
// machine code in.
void fmrb_app_native_attach(fmrb_app_task_context_t *ctx, mrb_state *mrb);

// The app ends: what was made and never put in, and what a compile cut short
// by fmrb_app_kill held, goes back.
void fmrb_app_native_release(fmrb_app_task_context_t *ctx);

// fmrb_app_kill, right before it deletes the app's task: returns when the task
// is not in the middle of taking or giving back memory, and keeps it from
// starting to. fmrb_app_native_release afterwards.
void fmrb_app_native_hold(fmrb_app_task_context_t *ctx);

#endif
