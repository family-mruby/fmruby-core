// M5GFX's PNG decoder once more, for POST /image: with its 45 KB of state in
// external RAM, where M5GFX's own takes them from the internal RAM.

#include <stdlib.h>
#include "esp_heap_caps.h"

#define malloc(n) heap_caps_malloc(n, MALLOC_CAP_SPIRAM)

#include "stackchan_pngle.h"
#include <lgfx/utility/lgfx_pngle.c>
