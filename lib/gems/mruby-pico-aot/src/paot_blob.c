/* Compiled files: is it ours, whole, and made from this very source. A
 * program that makes its code itself does without this file. */
#include <string.h>

#include "paot_bind_int.h"

static paot_blob_error look(const paot_blob_head *h, const uint8_t *blob, size_t size,
                            uint64_t source_hash, uint32_t source_size)
{
    if (size < sizeof *h || memcmp(h->magic, "PAOT", 4)) return PAOT_B_BROKEN;
    if (h->abi != PAOT_ABI) return PAOT_B_ABI;
    if (h->cpu != PAOT_CPU || !PAOT_CPU) return PAOT_B_CPU;
    size_t rest = size - sizeof *h;
    if (h->nrelocs > rest / 4 || h->image_size != rest - h->nrelocs * 4u ||
        h->image_size < sizeof(paot_unit_desc) || h->unit > h->image_size - sizeof(paot_unit_desc) ||
        h->unit % sizeof(void *) || h->text > h->image_size || (uint32_t)paot_hash(PAOT_HASH_INIT, blob + sizeof *h, rest) != h->check)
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
    return paot_load_code(mrb, p + sizeof h, h.nrelocs, h.image_size, h.unit, h.text, port, replaced);
}
