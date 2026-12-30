/*
 * port_fiber.h - the outside of the fiber port (port_fiber.c): what the
 * JavaScript host calls, and what the platform's C code needs to know about
 * a machine that only runs while it is being called.
 *
 * main() creates the first tasks and calls vTaskStartScheduler(), which leaves
 * main() for good (the runtime stays). From then on the host drives:
 *
 *     fmrb_edge_pump( max_ms );
 *     wait = fmrb_edge_next_ms();
 *
 * and calls again after `wait` ms, or sooner when input has arrived. 0 means
 * "there is more to do now", a negative value "nothing is waiting for the
 * time to pass". The wait is a value of its own rather than pump()'s return
 * value, because pump() is unwound and rewound by Asyncify and its return
 * value does not reach the JavaScript caller.
 */
#pragma once

#include <stdint.h>

#include "FreeRTOS.h"
#include "task.h"

#ifdef __cplusplus
extern "C" {
#endif

/* Run tasks until every one of them waits, or until max_ms have gone by
 * (looked at whenever a task yields or reads the clock). From JavaScript only,
 * never from a task. */
void fmrb_edge_pump( double max_ms );

/* When to call fmrb_edge_pump() again, in ms from now (see above). */
double fmrb_edge_next_ms( void );

/* The machine's memory was put into a new process, or into this one again:
 * the time since the last pump did not pass for it. A pump that comes more
 * than a second late does the same by itself. */
void fmrb_edge_resumed( void );

/* Hand the CPU back to the host and carry on in the same task at the next
 * pump. No other task runs in between: to the scheduler, nothing happened but
 * the time that went by. Does nothing outside a task. */
void vPortFiberPause( void );

/* The machine's clock (ms, monotonic, without the time it was put away) for code that may be polling it: pauses first when
 * this pump has used its time, or when the clock has been read very often
 * without moving. On a host whose clock stands still while wasm runs, a loop
 * that waits for a time to come would otherwise never end. */
double dPortFiberPollClockMs( void );

/* The stacks of a task: size and most ever used, in bytes, of its C stack and
 * of its Asyncify stack. */
typedef struct
{
    uint32_t ulStackBytes;
    uint32_t ulStackUsed;
    uint32_t ulAsyncBytes;
    uint32_t ulAsyncUsed;
} PortFiberStackInfo_t;

void vPortFiberStackInfo( TaskHandle_t xTask,
                          PortFiberStackInfo_t * pxInfo );

/* The most any task has used so far, deleted ones included. */
void vPortFiberStackPeaks( uint32_t * pulStackUsed,
                           uint32_t * pulAsyncUsed );

/* Counts since boot, for measuring. */
uint64_t ullPortFiberSwitches( void );
uint64_t ullPortFiberPauses( void );

#ifdef __cplusplus
}
#endif
