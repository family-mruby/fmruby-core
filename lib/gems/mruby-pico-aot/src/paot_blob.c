/* Compiled files: is it ours, whole, and made from this very source; then
 * the code goes into the VM's memory and its pointers are set. */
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

static paot_blob_error look(const paot_blob_head *h, const uint8_t *blob, size_t size,
                            uint64_t source_hash, uint32_t source_size)
{
    if (size < sizeof *h || memcmp(h->magic, "PAOT", 4)) return PAOT_B_BROKEN;
    if (h->abi != PAOT_ABI) return PAOT_B_ABI;
    if (h->cpu != PAOT_CPU || !PAOT_CPU) return PAOT_B_CPU;
    size_t rest = size - sizeof *h;
    if (h->nrelocs > rest / 4 || h->image_size != rest - h->nrelocs * 4u ||
        h->image_size < sizeof(paot_unit_desc) || h->unit > h->image_size - sizeof(paot_unit_desc) ||
        h->unit % sizeof(void *) || (uint32_t)paot_hash(PAOT_HASH_INIT, blob + sizeof *h, rest) != h->check)
        return PAOT_B_BROKEN;
    for (uint32_t i = 0; i < h->nrelocs; i++) {
        uint32_t at;
        memcpy(&at, blob + sizeof *h + i * 4u, 4);
        if (at > h->image_size - sizeof(void *) || at % 2) return PAOT_B_BROKEN;
    }
    if (h->source_hash != source_hash || h->source_size != source_size) return PAOT_B_SOURCE;
    return PAOT_B_OK;
}

paot_blob_error paot_load_blob(mrb_state *mrb, const void *blob, size_t size,
                               uint64_t source_hash, uint32_t source_size,
                               const paot_port *port, int *replaced)
{
    const uint8_t *p = blob;
    paot_blob_head h;
    memcpy(&h, p, size < sizeof h ? size : sizeof h);
    paot_blob_error e = look(&h, p, size, source_hash, source_size);
    if (e) return e;

    /* From a page on: the instructions that hold half an address need that
     * (tools/paotblob). Whole lines, so that code_ready touches nothing else. */
    uintptr_t line = (port->code_align ? port->code_align : 16) - 1u;
    size_t room = ((size_t)h.image_size + line) & ~line;
    void *block = mrb_malloc_simple(mrb, room + 4095);
    if (!block) return PAOT_B_NOMEM;
    uint8_t *code = (uint8_t *)(((uintptr_t)block + 4095) & ~(uintptr_t)4095);
    const uint8_t *relocs = p + sizeof h;
    memcpy(code, relocs + h.nrelocs * 4u, h.image_size);
    memset(code + h.image_size, 0, room - h.image_size);
    for (uint32_t i = 0; i < h.nrelocs; i++) {
        uint32_t at;
        memcpy(&at, relocs + i * 4u, 4);
        uintptr_t v;
        memcpy(&v, code + at, sizeof v);
        v += (uintptr_t)code;
        memcpy(code + at, &v, sizeof v);
    }
    if (port->code_ready && !port->code_ready(code, room)) {
        mrb_free(mrb, block);
        return PAOT_B_CODE;
    }
    int n = paot_attach_code(mrb, (const paot_unit_desc *)(void *)(code + h.unit), port, block);
    if (replaced) *replaced = n;
    return PAOT_B_OK;
}
