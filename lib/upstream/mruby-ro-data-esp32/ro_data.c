// mrb_ro_data_p for the ESP32 firmware (MRB_USE_CUSTOM_RO_DATA_P, set in
// lib/upstream/family_mruby_esp32.rb and mruby_abi_defines.cmake).
//
// mruby asks this whether a pointer is read-only data of the program. Without
// it (mruby's default outside Linux/macOS link layouts) the answer is always
// no, and mrb_read_irep copies every byte code array and every string literal
// of an irep linked into the firmware into the VM's pool: the gems' mrblib at
// every mrb_open, and a built-in app's whole program (the shell, about 97 KB
// of byte code) at its spawn. With a yes, the irep points at the firmware
// instead (MRB_ISEQ_NO_FREE, static pool strings, static symbol names), as
// mruby does on a host.
//
// The range is the app image's own .flash.rodata (_rodata_start ..
// _rodata_end, from ESP-IDF's sections.ld), not the whole DROM window: on the
// S3 the external RAM (the VM pools themselves) and the memory-mapped
// partitions (littlefs) are mapped into the same address space, and data
// there can change. On the P4 the external RAM has addresses of its own, but
// the memory-mapped partitions (storage, font_ja) share the flash window;
// esp_mmu_map places them outside the app image's reserved range, which holds
// this one.
#include <stdbool.h>

extern char _rodata_start;
extern char _rodata_end;

bool mrb_ro_data_p(const char *p)
{
    return p >= &_rodata_start && p < &_rodata_end;
}
