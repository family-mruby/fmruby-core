/*
 * stats_edge.c - numbers for the tools (edge/tools/): the port's counters and
 * the memory in use, as doubles for JavaScript.
 */

#include <malloc.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>

#include <emscripten/emscripten.h>

#include "FreeRTOS.h"
#include "task.h"

#include "port_fiber.h"

EMSCRIPTEN_KEEPALIVE double fmrb_edge_switches(void)
{
    return (double)ullPortFiberSwitches();
}

EMSCRIPTEN_KEEPALIVE double fmrb_edge_pauses(void)
{
    return (double)ullPortFiberPauses();
}

/* The kernel's tick, one a millisecond of the machine's time. */
EMSCRIPTEN_KEEPALIVE double fmrb_edge_ticks(void)
{
    return (double)xTaskGetTickCount();
}

EMSCRIPTEN_KEEPALIVE double fmrb_edge_heap_used(void)
{
    return (double)mallinfo().uordblks;
}

/* How far the wasm memory has been touched by data and heap. What lies above
 * it, up to the memory's size, has never been used. */
EMSCRIPTEN_KEEPALIVE double fmrb_edge_memory_top(void)
{
    return (double)(uintptr_t)sbrk(0);
}

/* The stacks of every task, to stdout. Called between pumps. */
EMSCRIPTEN_KEEPALIVE void fmrb_edge_print_stacks(void)
{
    UBaseType_t n = uxTaskGetNumberOfTasks();
    TaskStatus_t *st = malloc(sizeof(*st) * n);
    uint32_t c, a;
    if (!st) return;
    n = uxTaskGetSystemState(st, n, NULL);
    for (UBaseType_t i = 0; i < n; i++) {
        PortFiberStackInfo_t info;
        vPortFiberStackInfo(st[i].xHandle, &info);
        printf("stack %-16s C %6u of %6u, Asyncify %5u of %5u\n", st[i].pcTaskName,
               (unsigned)info.ulStackUsed, (unsigned)info.ulStackBytes,
               (unsigned)info.ulAsyncUsed, (unsigned)info.ulAsyncBytes);
    }
    free(st);
    vPortFiberStackPeaks(&c, &a);
    printf("stack most of the tasks deleted so far: C %u, Asyncify %u\n",
           (unsigned)c, (unsigned)a);
}
