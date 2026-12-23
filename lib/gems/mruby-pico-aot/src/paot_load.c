/* Machine code goes into the VM's memory, its pointers are set, and its
 * methods are put in. */
#include <string.h>

#include "paot_bind_int.h"

uint64_t paot_hash(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n--) h = (h ^ *b++) * 1099511628211ull;
    return h;
}

const char *paot_blob_error_text(paot_blob_error e)
{
    static const char *const text[] = {
        "ok",
        "it is not a compiled file, or not a whole one",
        "it was made by another version of mruby-pico-aot; make it again",
        "it was made for another CPU",
        "it was made from another version of the .rb; make it again",
        "no memory",
        "the memory cannot be made to run code"
    };
    return text[e];
}

paot_blob_error paot_load_code(mrb_state *mrb, const void *relocs, uint32_t nrelocs,
                               uint32_t image_size, uint32_t unit, uint32_t text, const paot_port *port, int *replaced)
{
    /* From a page on: the instructions that hold half an address need that
     * (tools/paotblob). Whole lines, so that code_ready touches nothing else. */
    uintptr_t line = (port->code_align ? port->code_align : 16) - 1u;
    size_t room = ((size_t)image_size + line) & ~line;
    void *block = mrb_malloc_simple(mrb, room + 4095);
    if (!block) return PAOT_B_NOMEM;
    uint8_t *code = (uint8_t *)(((uintptr_t)block + 4095) & ~(uintptr_t)4095);
    const uint8_t *runs = port->code_runs_at ? port->code_runs_at(code, room) : code;
    if (!runs) {
        mrb_free(mrb, block);
        return PAOT_B_CODE;
    }
    const uint8_t *list = relocs;
    memcpy(code, list + nrelocs * 4u, image_size);
    memset(code + image_size, 0, room - image_size);
    for (uint32_t i = 0; i < nrelocs; i++) {
        uint32_t at;
        memcpy(&at, list + i * 4u, 4);
        uintptr_t v;
        memcpy(&v, code + at, sizeof v);
        v += (uintptr_t)(v < text ? runs : code);
        memcpy(code + at, &v, sizeof v);
    }
    if (port->code_ready && !port->code_ready(code, room)) {
        mrb_free(mrb, block);
        return PAOT_B_CODE;
    }
    int n = paot_attach_code(mrb, (const paot_unit_desc *)(void *)(code + unit), port, block);
    if (replaced) *replaced = n;
    return PAOT_B_OK;
}

paot_blob_error paot_load_made(mrb_state *mrb, const uint32_t *head, const paot_port *port, int *replaced)
{
    /* the image begins with the size of its code where that has an address of
     * its own, and with 0 where all of it is at one (paot_image.c) */
    return paot_load_code(mrb, head + 3, head[0], head[1], head[2], head[3 + head[0]], port, replaced);
}
