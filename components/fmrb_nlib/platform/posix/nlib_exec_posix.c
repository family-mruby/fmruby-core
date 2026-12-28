// Machine code on an x86-64 Linux (the simulation, the native program). The
// browser build and other CPUs have none.
#if defined(__x86_64__) && defined(__linux__)
#ifndef _GNU_SOURCE
#define _GNU_SOURCE
#endif
#include <pthread.h>
#include <sys/mman.h>
#endif

#include "nlib_exec.h"
#include "nlib_image.h"

#if defined(__x86_64__) && defined(__linux__)

uint16_t nlib_exec_cpu(void)
{
    return NLIB_CPU_X86_64;
}

uint8_t *nlib_exec_alloc(size_t size, const uint8_t **runs)
{
    void *p = mmap(NULL, size, PROT_READ | PROT_WRITE, MAP_PRIVATE | MAP_ANONYMOUS, -1, 0);
    if (p == MAP_FAILED) return NULL;
    *runs = p;
    return p;
}

// Not writable from here on: an app's data in it would be found at once
bool nlib_exec_ready(uint8_t *code, size_t size)
{
    return mprotect(code, size, PROT_READ | PROT_EXEC) == 0;
}

void nlib_exec_free(uint8_t *code, size_t size)
{
    munmap(code, size);
}

size_t nlib_exec_stack_left(void)
{
    pthread_attr_t a;
    void *low = NULL;
    size_t size = 0;
    if (pthread_getattr_np(pthread_self(), &a) != 0) return 0;
    pthread_attr_getstack(&a, &low, &size);
    pthread_attr_destroy(&a);
    const uint8_t *here = __builtin_frame_address(0);
    return here > (uint8_t *)low ? (size_t)(here - (uint8_t *)low) : 0;
}

#else

uint16_t nlib_exec_cpu(void) { return NLIB_CPU_NONE; }

uint8_t *nlib_exec_alloc(size_t size, const uint8_t **runs)
{
    (void)size;
    (void)runs;
    return NULL;
}

bool nlib_exec_ready(uint8_t *code, size_t size)
{
    (void)code;
    (void)size;
    return false;
}

void nlib_exec_free(uint8_t *code, size_t size)
{
    (void)code;
    (void)size;
}

size_t nlib_exec_stack_left(void) { return 0; }

#endif
