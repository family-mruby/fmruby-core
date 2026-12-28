#pragma once

// The code of C libraries that apps have open (doc/native_lib/plan.md): one
// copy per library in PSRAM outside every app's pool, counted, and freed when
// the last app has let go of it. A copy is never written once it runs. What a
// library allocates is not here: that is in the calling app's pool
// (lib/gems/picoruby-fmrb-native-lib).

#include <stdbool.h>
#include <stdint.h>
#include "nlib_image.h"

typedef struct fmrb_nlib_code fmrb_nlib_code_t;

// Read path, or share the copy that is there. app: the caller's app id.
// Runs on the app's own task, reads the file with no lock held, and may wait
// for another app that is loading the same library.
nlib_status_t fmrb_nlib_open(int app, const char *path, const fmrb_nlib_host_t *host,
                             bool (*stop)(void), fmrb_nlib_code_t **out);
void fmrb_nlib_close(int app, fmrb_nlib_code_t *code);

const fmrb_nlib_func_t *fmrb_nlib_funcs(const fmrb_nlib_code_t *code, uint32_t *count);
uint32_t fmrb_nlib_stack(const fmrb_nlib_code_t *code);
// Is [p, p + n) in the library's constants
bool fmrb_nlib_in_image(const fmrb_nlib_code_t *code, const void *p, size_t n);

// The app is over and its task runs nothing any more: gives back every use it
// still has. From the end of its VM, normal or forced (destroy_vm).
void fmrb_nlib_app_ended(int app);

// For a forced kill: no task is inside the short windows of this file while it
// is held, so one can be deleted.
void fmrb_nlib_hold(void);
void fmrb_nlib_release(void);
