#pragma once

// Memory that runs code, and the stack of this task: one implementation per
// platform (platform/).

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

// NLIB_CPU_* of the .fnl files this machine runs; NLIB_CPU_NONE: none
uint16_t nlib_exec_cpu(void);

// Memory for an image of size bytes, on a page of 4096, outside every pool.
// *runs: where the CPU runs what is written there. NULL: there is none.
uint8_t *nlib_exec_alloc(size_t size, const uint8_t **runs);
// Make what was written fit to run. Nothing is written there from now on.
bool nlib_exec_ready(uint8_t *code, size_t size);
void nlib_exec_free(uint8_t *code, size_t size);

// Bytes left of the stack the caller runs on
size_t nlib_exec_stack_left(void);
