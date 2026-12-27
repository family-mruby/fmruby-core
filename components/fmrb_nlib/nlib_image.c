// Checks and relocates a .fnl (nlib_image.h). Every value that comes from the
// file is compared with a bound before it is used.
#include <string.h>

#include "nlib_image.h"

#define PTR ((uint32_t)sizeof(void *))
#define PAGE 4096u

const char *nlib_status_text(nlib_status_t s)
{
    static const char *const text[] = {
        [NLIB_OK] = "ok",
        [NLIB_NO_CPU] = "this build cannot run machine code from a file",
        [NLIB_NO_FILE] = "no such file",
        [NLIB_READ] = "the file cannot be read",
        [NLIB_NOT_FNL] = "it is not a .fnl file",
        [NLIB_API] = "it was made for another version of the firmware's table",
        [NLIB_CPU] = "it was made for another CPU",
        [NLIB_SHORT] = "the file is broken (its size)",
        [NLIB_HEAD] = "the file is broken (its head)",
        [NLIB_HASH] = "the file is broken (its hash)",
        [NLIB_RELOC] = "the file is broken (its addresses)",
        [NLIB_FUNCS] = "the file is broken (its functions)",
        [NLIB_NO_PSRAM] = "the system has not enough PSRAM for the code",
        [NLIB_EXEC] = "the memory cannot be made to run code",
        [NLIB_FULL] = "too many libraries are open",
        [NLIB_STOPPED] = "the app is ending",
    };
    return (unsigned)s < sizeof(text) / sizeof(text[0]) && text[s] ? text[s] : "unknown";
}

uint64_t nlib_hash(uint64_t h, const void *p, size_t n)
{
    const uint8_t *b = p;
    while (n--) h = (h ^ *b++) * 1099511628211ull;
    return h;
}

uint64_t nlib_head_hash(const nlib_head_t *h)
{
    return nlib_hash(NLIB_HASH_INIT, h, offsetof(nlib_head_t, hash));
}

nlib_status_t nlib_head_check(const nlib_head_t *h, uint16_t cpu, uint64_t file_size)
{
    if (memcmp(h->magic, "FNL\1", 4) != 0) return NLIB_NOT_FNL;
    if (h->api != FMRB_NLIB_API) return NLIB_API;
    if (h->cpu != cpu) return NLIB_CPU;
    const uint32_t size = h->image_size;
    if (size == 0 || size > NLIB_IMAGE_MAX || size % 8 != 0 || h->reserved != 0) return NLIB_HEAD;
    if (h->text_size == 0 || h->text_size >= size) return NLIB_HEAD;
    if (h->relocs > size / PTR) return NLIB_HEAD;
    if (h->stack == 0 || h->stack > NLIB_STACK_MAX) return NLIB_HEAD;
    if (h->nfuncs == 0 || h->nfuncs > FMRB_NLIB_FUNCS_MAX || h->funcs % 8 != 0 ||
        h->funcs < h->text_size || h->funcs >= size ||
        h->nfuncs * sizeof(fmrb_nlib_func_t) > size - h->funcs) return NLIB_HEAD;
    if (h->host % 8 != 0 || h->host < h->text_size || h->host >= size || size - h->host < PTR) return NLIB_HEAD;
    if (file_size != sizeof(*h) + (uint64_t)size + (uint64_t)h->relocs * 4) return NLIB_SHORT;
    return NLIB_OK;
}

nlib_status_t nlib_relocate(const nlib_head_t *h, uint8_t *code, const uint8_t *runs,
                            const uint32_t *relocs, size_t n, uint32_t *end)
{
    const uint32_t size = h->image_size;
    for (size_t i = 0; i < n; i++) {
        const uint32_t at = relocs[i] & ~1u;
        if (at < *end || at > size - PTR) return NLIB_RELOC;
        *end = at + PTR;
        uintptr_t v;
        memcpy(&v, code + at, sizeof(v));
        if (relocs[i] & 1u) {
            // Half an address in an instruction: as code starts on a page,
            // the other half stays as it is. It may name the page after.
            if (h->cpu != NLIB_CPU_ESP32P4 || (v & 0x7f) != 0x37 || (v & ~(uintptr_t)0xfff) > size + PAGE) return NLIB_RELOC;
            v += (uintptr_t)code;
        } else {
            if (at % PTR != 0 || v > size) return NLIB_RELOC;
            v += (uintptr_t)(v < h->text_size ? runs : code);
        }
        memcpy(code + at, &v, sizeof(v));
    }
    return NLIB_OK;
}

// A text that ends inside the image
static bool text_ok(const nlib_head_t *h, const uint8_t *code, const char *p, size_t max)
{
    const uintptr_t at = (uintptr_t)p - (uintptr_t)code;
    if (at < h->text_size || at >= h->image_size) return false;
    const size_t room = h->image_size - at;
    const char *end = memchr(p, 0, room < max + 1 ? room : max + 1);
    return end && end != p;
}

nlib_status_t nlib_finish(const nlib_head_t *h, uint8_t *code, const uint8_t *runs,
                          const fmrb_nlib_host_t *host, const fmrb_nlib_func_t **funcs)
{
    memcpy(code + h->host, &host, sizeof(host));
    const fmrb_nlib_func_t *f = (const fmrb_nlib_func_t *)(const void *)(code + h->funcs);
    for (uint32_t i = 0; i < h->nfuncs; i++) {
        char arg[FMRB_NLIB_ARGS + 1];
        uint8_t kind[FMRB_NLIB_ARGS + 1];
        if (!text_ok(h, code, f[i].name, FMRB_NLIB_NAME_MAX) ||
            !text_ok(h, code, f[i].types, FMRB_NLIB_ARGS * 2 + 3) ||
            nlib_types(f[i].types, arg, kind) < 0) return NLIB_FUNCS;
        const uintptr_t at = (uintptr_t)f[i].fn - (uintptr_t)runs;
        if (at >= h->text_size || (h->cpu == NLIB_CPU_ESP32P4 && at % 2 != 0)) return NLIB_FUNCS;
    }
    *funcs = f;
    return NLIB_OK;
}

int nlib_types(const char *types, char arg[FMRB_NLIB_ARGS + 1], uint8_t kind[FMRB_NLIB_ARGS + 1])
{
    const char *p = types;
    for (int n = 0; n <= FMRB_NLIB_ARGS; n++) {
        const bool result = *p == '>';
        if (result) p++;
        const char c = *p++;
        if (c == 0 || !strchr(result ? "vifsh" : "ifsShx", c)) return -1;
        arg[n] = c;
        kind[n] = 0;
        if (c == 'h' || c == 'x') {
            if (*p < '0' || *p > '9') return -1;
            kind[n] = (uint8_t)(*p++ - '0');
        }
        if (result) return *p == 0 ? n : -1;
    }
    return -1;
}
