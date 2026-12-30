/*
 * Cooperative FreeRTOS port on Emscripten fibers: the same scheduling as
 * port.c, without threads (doc/cloudflare/plan.md). For hosts that allow
 * neither wasm threads nor a call that sleeps, such as a Cloudflare Worker.
 *
 * What is the same as port.c: one task runs at a time and keeps the CPU until
 * it blocks or yields; the tick is derived from the wall clock and fed to the
 * kernel at every switch and by idle; the critical-section macros only count.
 * port.c's header explains those.
 *
 * What differs:
 *
 *   - A task's thread is an emscripten_fiber_t: a C stack and an Asyncify
 *     stack in linear memory. A switch is emscripten_fiber_swap(), which
 *     unwinds the running task's wasm frames into its Asyncify stack and
 *     rewinds the next one's.
 *
 *   - Nothing sleeps. When every task waits, idle swaps to the host fiber,
 *     which is fmrb_edge_pump() returning to JavaScript, and says when the
 *     next timeout is due. JavaScript calls fmrb_edge_pump() again then, or
 *     when input arrives (port_fiber.h).
 *
 *   - A pump also ends when its time is used up, at the next yield or the
 *     next look at the clock (dPortFiberPollClockMs()), with the running task
 *     left where it is.
 *
 *   - Time in which nobody called is not the machine's time. A machine may be
 *     put away for a day, in memory or saved and resumed in another process,
 *     and the day must neither be fed to the kernel tick by tick nor end every
 *     wait at once. prvNowMs() is the clock without those gaps.
 *
 *   - The clock may stand still while wasm runs (it does on a Cloudflare
 *     Worker, between two I/O events), so a pump is also bounded by a number
 *     of switches and of clock reads, neither of which looks at the time.
 *
 * Stacks: a task runs on the kernel's own block when that is at least
 * portHOSTED_MIN_TASK_STACK_BYTES, else on one of that size allocated here.
 * Both the C stack and the Asyncify stack are filled with a pattern, which
 * gives the most ever used and shows an overflow of the C stack at the next
 * switch. Asyncify itself traps ("unreachable") when its stack was too small.
 *
 * Thread-local variables: without threads __thread is a plain global. The
 * edge build puts them all in one section, fmrb_tls (edge/CMakeLists.txt),
 * and a switch saves and restores that section, along with errno.
 */

#include <assert.h>
#include <errno.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <emscripten/emscripten.h>
#include <emscripten/fiber.h>
#include <emscripten/stack.h>

#include "FreeRTOS.h"
#include "task.h"
/* For TlsDeleteCallbackFunction_t: FreeRTOS.h pulls this in only on ESP_PLATFORM. */
#include "freertos/idf_additions.h"

#include "port_clock.h"
#include "port_fiber.h"
#include "port_hosted.h"

/*-----------------------------------------------------------*/

/* Smallest C stack a task may get, as in port.c. */
#ifndef portHOSTED_MIN_TASK_STACK_BYTES
    #define portHOSTED_MIN_TASK_STACK_BYTES    ( 64 * 1024 )
#endif

/* Where a task's wasm frames go while it does not run. Measured in
 * doc/cloudflare/report/e1.md. */
#ifndef portFIBER_ASYNC_STACK_BYTES
    #define portFIBER_ASYNC_STACK_BYTES    ( 32 * 1024 )
#endif

/* fmrb_edge_pump()'s own frame, and what called it inside wasm (nothing). */
#ifndef portFIBER_HOST_ASYNC_STACK_BYTES
    #define portFIBER_HOST_ASYNC_STACK_BYTES    ( 4 * 1024 )
#endif

/* Switches in one pump before it ends whatever the clock says. */
#ifndef portFIBER_PUMP_MAX_SWITCHES
    #define portFIBER_PUMP_MAX_SWITCHES    ( 5000 )
#endif

/* Reads of the same clock value, without a switch, before the pump ends. */
#ifndef portFIBER_MAX_STILL_READS
    #define portFIBER_MAX_STILL_READS    ( 2000 )
#endif

/* A pump that comes later than this after it was due (nextMs) means that the
 * machine was put away; the time beyond the due moment is left out. Shorter
 * delays are a busy host, and the kernel catches up. */
#ifndef portFIBER_MAX_LATE_MS
    #define portFIBER_MAX_LATE_MS    ( 1000.0 )
#endif

/* tasks.c fills a stack with the same byte (tskSTACK_FILL_BYTE), and
 * uxTaskGetStackHighWaterMark() looks for it. */
#define portFIBER_FILL_BYTE     ( 0xa5U )
#define portFIBER_FILL_WORD     ( 0xa5a5a5a5U )
#define portFIBER_GUARD_WORDS   ( 4 )
#define portFIBER_STACK_ALIGN   ( 16U )

/* freertos_tasks_c_additions.h (this directory) */
BaseType_t xPortHostedNextTimeoutAtOrBelow( UBaseType_t uxMaxPriority,
                                            TickType_t * pxTick );

typedef struct THREAD
{
    emscripten_fiber_t xFiber;
    TaskFunction_t pxCode;
    void * pvParams;
    BaseType_t xDying;
    uint8_t * pucStack;       /* low end of the C stack */
    size_t xStackBytes;
    void * pvOwnStack;        /* to free, when it is not the kernel's block */
    uint8_t * pucAsync;       /* low end of the Asyncify stack */
    void * pvTls;             /* this task's copy of the fmrb_tls section */
    int iErrno;
} Thread_t;

/* The record lives at the top of the kernel's stack block, found from a task
 * handle the way port.c does it. */
static inline Thread_t * prvGetThreadFromTask( TaskHandle_t xTask )
{
    StackType_t * pxTopOfStack = *( StackType_t ** ) xTask;

    return ( Thread_t * ) ( pxTopOfStack + 1 );
}

/*-----------------------------------------------------------*/

static volatile BaseType_t uxCriticalNesting;
static BaseType_t xSchedulerStarted = pdFALSE;

/* Tick bookkeeping (port.c). */
static double dTickBaseMs;
static uint64_t ullTicksFed;
static BaseType_t xInCatchUp = pdFALSE;
static uint32_t ulMaxTickBurst;
static uint64_t ullCatchUpCalls;

static PortHostedPollHook_t pxPollHook;
static PortHostedDeleteHook_t pxDeleteHook;

/* The host side: fmrb_edge_pump(). */
static emscripten_fiber_t xHostFiber;
static uint8_t ucHostAsync[ portFIBER_HOST_ASYNC_STACK_BYTES ] __attribute__( ( aligned( 16 ) ) );
static BaseType_t xHostReady = pdFALSE;
static BaseType_t xInPump = pdFALSE;
static double dPumpEndMs;
static uint32_t ulPumpSwitches;

/* What fmrb_edge_next_ms() answers from. */
typedef enum { WAKE_NOW, WAKE_AT, WAKE_NEVER } Wake_t;
static Wake_t eWake = WAKE_NEVER;
static double dWakeAtMs;

/* The clock without the time the machine was put away. */
static double dAwayMs;
static double dPumpEndedMs;

static double dLastPollMs = -1.0;
static uint32_t ulStillReads;

static uint64_t ullSwitches;
static uint64_t ullPauses;
static uint32_t ulPeakStack;
static uint32_t ulPeakAsync;

/* The section every __thread variable of this build is in. Weak: a program
 * without any (the PoC) has no such section. */
extern uint8_t __start_fmrb_tls[] __attribute__( ( weak ) );
extern uint8_t __stop_fmrb_tls[] __attribute__( ( weak ) );
static uint8_t * pucTlsInitial;

/*-----------------------------------------------------------*/

static double prvNowMs( void )
{
    return dPortClockNowMs() - dAwayMs;
}

/* Leave out the time since dSince. */
static void prvSkipTimeSince( double dSince )
{
    double dGap = prvNowMs() - dSince;

    if( dGap > 0.0 )
    {
        dAwayMs += dGap;
    }
}

static size_t prvTlsBytes( void )
{
    return ( size_t ) ( __stop_fmrb_tls - __start_fmrb_tls );
}

static void prvFatal( const char * pcWhat,
                      TaskHandle_t xTask )
{
    fprintf( stderr, "fiber port: %s (task %s)\n", pcWhat,
             ( xTask != NULL ) ? pcTaskGetName( xTask ) : "-" );
    abort();
}

/* The initial values, taken before the first task exists. */
static void prvTlsCaptureInitial( void )
{
    size_t xBytes = prvTlsBytes();

    if( ( pucTlsInitial != NULL ) || ( xBytes == 0 ) )
    {
        return;
    }

    pucTlsInitial = malloc( xBytes );

    if( pucTlsInitial == NULL )
    {
        prvFatal( "no memory for the thread-local image", NULL );
    }

    memcpy( pucTlsInitial, __start_fmrb_tls, xBytes );
}

/*-----------------------------------------------------------*/

/*
 * Hand the kernel every tick that has elapsed since the last time (port.c's
 * prvCatchUpTicks).
 */
static BaseType_t prvCatchUpTicks( void )
{
    BaseType_t xSwitchRequired = pdFALSE;
    uint64_t ullDue;
    uint32_t ulBurst = 0;

    if( ( xSchedulerStarted == pdFALSE ) || ( uxCriticalNesting != 0 ) || ( xInCatchUp != pdFALSE ) )
    {
        return pdFALSE;
    }

    xInCatchUp = pdTRUE;
    ullCatchUpCalls++;

    ullDue = ( uint64_t ) ( ( prvNowMs() - dTickBaseMs ) / ( double ) portTICK_PERIOD_MS );

    while( ullTicksFed < ullDue )
    {
        ullTicksFed++;
        ulBurst++;

        if( xTaskIncrementTick() != pdFALSE )
        {
            xSwitchRequired = pdTRUE;
        }
    }

    if( ulBurst > ulMaxTickBurst )
    {
        ulMaxTickBurst = ulBurst;
    }

    if( ( pxPollHook != NULL ) && ( pxPollHook() != pdFALSE ) )
    {
        xSwitchRequired = pdTRUE;
    }

    xInCatchUp = pdFALSE;
    return xSwitchRequired;
}

void vPortHostedSetPollHook( PortHostedPollHook_t pxHook )
{
    pxPollHook = pxHook;
}

void vPortHostedSetDeleteHook( PortHostedDeleteHook_t pxHook )
{
    pxDeleteHook = pxHook;
}

BaseType_t xPortHostedTaskMayBlock( void )
{
    if( ( xInPump == pdFALSE ) || ( xSchedulerStarted == pdFALSE ) || ( uxCriticalNesting != 0 ) )
    {
        return pdFALSE;
    }

    if( xTaskGetSchedulerState() != taskSCHEDULER_RUNNING )
    {
        return pdFALSE;
    }

    return ( xTaskGetCurrentTaskHandle() != xTaskGetIdleTaskHandle() ) ? pdTRUE : pdFALSE;
}

/* port.c watches the clock for a while after a frame; the host's timer wakes
 * this port, so there is nothing to note. */
void vPortHostedNoteFrame( void )
{
}

uint32_t ulPortGetMaxTickBurst( void )
{
    return ulMaxTickBurst;
}

void vPortResetMaxTickBurst( void )
{
    ulMaxTickBurst = 0;
}

uint64_t ullPortGetTickCatchUpCalls( void )
{
    return ullCatchUpCalls;
}

/*-----------------------------------------------------------*/

static uint32_t prvStackUsed( const Thread_t * pxThread )
{
    const uint32_t * pulWord = ( const uint32_t * ) pxThread->pucStack;
    const uint32_t * pulEnd = ( const uint32_t * ) ( pxThread->pucStack + pxThread->xStackBytes );

    while( ( pulWord < pulEnd ) && ( *pulWord == portFIBER_FILL_WORD ) )
    {
        pulWord++;
    }

    return ( uint32_t ) ( ( const uint8_t * ) pulEnd - ( const uint8_t * ) pulWord );
}

/* The Asyncify stack grows up. */
static uint32_t prvAsyncUsed( const Thread_t * pxThread )
{
    const uint32_t * pulBase = ( const uint32_t * ) pxThread->pucAsync;
    const uint32_t * pulWord = ( const uint32_t * ) ( pxThread->pucAsync + portFIBER_ASYNC_STACK_BYTES );

    while( ( pulWord > pulBase ) && ( pulWord[ -1 ] == portFIBER_FILL_WORD ) )
    {
        pulWord--;
    }

    return ( uint32_t ) ( ( const uint8_t * ) pulWord - ( const uint8_t * ) pulBase );
}

static void prvNotePeaks( const Thread_t * pxThread )
{
    uint32_t ulStack = prvStackUsed( pxThread );
    uint32_t ulAsync = prvAsyncUsed( pxThread );

    if( ulStack > ulPeakStack )
    {
        ulPeakStack = ulStack;
    }

    if( ulAsync > ulPeakAsync )
    {
        ulPeakAsync = ulAsync;
    }
}

static void prvCheckStack( const Thread_t * pxThread,
                           TaskHandle_t xTask )
{
    const uint32_t * pulWord = ( const uint32_t * ) pxThread->pucStack;
    int i;

    for( i = 0; i < portFIBER_GUARD_WORDS; i++ )
    {
        if( pulWord[ i ] != portFIBER_FILL_WORD )
        {
            prvFatal( "C stack overflow", xTask );
        }
    }
}

void vPortFiberStackInfo( TaskHandle_t xTask,
                          PortFiberStackInfo_t * pxInfo )
{
    const Thread_t * pxThread = prvGetThreadFromTask( xTask );

    pxInfo->ulStackBytes = ( uint32_t ) pxThread->xStackBytes;
    pxInfo->ulStackUsed = prvStackUsed( pxThread );
    pxInfo->ulAsyncBytes = portFIBER_ASYNC_STACK_BYTES;
    pxInfo->ulAsyncUsed = prvAsyncUsed( pxThread );
}

void vPortFiberStackPeaks( uint32_t * pulStackUsed,
                           uint32_t * pulAsyncUsed )
{
    *pulStackUsed = ulPeakStack;
    *pulAsyncUsed = ulPeakAsync;
}

uint64_t ullPortFiberSwitches( void )
{
    return ullSwitches;
}

uint64_t ullPortFiberPauses( void )
{
    return ullPauses;
}

/*-----------------------------------------------------------*/

static BaseType_t prvPumpIsOver( void )
{
    return ( ( ulPumpSwitches >= portFIBER_PUMP_MAX_SWITCHES ) ||
             ( prvNowMs() >= dPumpEndMs ) ) ? pdTRUE : pdFALSE;
}

/*
 * Leave the running task for another fiber (the next task's, or the host's)
 * and return when somebody comes back to it. A task that is being deleted is
 * never come back to: its stacks are freed by vPortCleanUpTCB(), which runs on
 * another task, after this swap is complete.
 */
static void prvLeaveTask( Thread_t * pxThread,
                          emscripten_fiber_t * pxTarget )
{
    /* Critical nesting belongs to the task, as in port.c. */
    BaseType_t uxSavedCriticalNesting = uxCriticalNesting;
    size_t xTls = prvTlsBytes();

    pxThread->iErrno = errno;

    if( xTls != 0 )
    {
        memcpy( pxThread->pvTls, __start_fmrb_tls, xTls );
    }

    emscripten_fiber_swap( &pxThread->xFiber, pxTarget );

    if( xTls != 0 )
    {
        memcpy( __start_fmrb_tls, pxThread->pvTls, xTls );
    }

    errno = pxThread->iErrno;
    uxCriticalNesting = uxSavedCriticalNesting;
}

/* The first thing a new task's fiber runs. */
static void prvTaskEntry( void * pvParams )
{
    Thread_t * pxThread = pvParams;
    size_t xTls = prvTlsBytes();

    if( xTls != 0 )
    {
        memcpy( __start_fmrb_tls, pucTlsInitial, xTls );
    }

    errno = 0;
    uxCriticalNesting = 0;

    pxThread->pxCode( pxThread->pvParams );

    /* A task function must not return; vTaskDelete( NULL ) is the way out. */
    prvFatal( "a task function returned", xTaskGetCurrentTaskHandle() );
}

/*-----------------------------------------------------------*/

EMSCRIPTEN_KEEPALIVE
void fmrb_edge_resumed( void )
{
    prvSkipTimeSince( dPumpEndedMs );
}

EMSCRIPTEN_KEEPALIVE
void fmrb_edge_pump( double max_ms )
{
    double dDue;

    if( ( xSchedulerStarted == pdFALSE ) || ( xInPump != pdFALSE ) )
    {
        return;
    }

    if( xHostReady == pdFALSE )
    {
        emscripten_fiber_init_from_current_context( &xHostFiber, ucHostAsync, sizeof( ucHostAsync ) );
        xHostReady = pdTRUE;
    }

    dDue = ( ( eWake == WAKE_AT ) && ( dWakeAtMs > dPumpEndedMs ) ) ? dWakeAtMs : dPumpEndedMs;

    if( prvNowMs() - dDue > portFIBER_MAX_LATE_MS )
    {
        prvSkipTimeSince( dDue );
    }

    xInPump = pdTRUE;
    dPumpEndMs = prvNowMs() + max_ms;
    ulPumpSwitches = 0;
    ulStillReads = 0;
    eWake = WAKE_NOW;

    /* The current task is the one to run: it left either in idle, or in a
     * switch that had already chosen it, or in a pause. */
    emscripten_fiber_swap( &xHostFiber, &prvGetThreadFromTask( xTaskGetCurrentTaskHandle() )->xFiber );

    xInPump = pdFALSE;
    dPumpEndedMs = prvNowMs();
}

EMSCRIPTEN_KEEPALIVE
double fmrb_edge_next_ms( void )
{
    double dLeft;

    switch( eWake )
    {
        case WAKE_NOW:
            return 0.0;

        case WAKE_NEVER:
            return -1.0;

        default:
            dLeft = dWakeAtMs - prvNowMs();
            return ( dLeft > 0.0 ) ? dLeft : 0.0;
    }
}

void vPortFiberPause( void )
{
    if( xInPump == pdFALSE )
    {
        return;
    }

    ullPauses++;
    eWake = WAKE_NOW;
    prvLeaveTask( prvGetThreadFromTask( xTaskGetCurrentTaskHandle() ), &xHostFiber );
}

double dPortFiberPollClockMs( void )
{
    double dNow = prvNowMs();

    if( xInPump == pdFALSE )
    {
        return dNow;
    }

    if( dNow != dLastPollMs )
    {
        dLastPollMs = dNow;
        ulStillReads = 0;
    }
    else
    {
        ulStillReads++;
    }

    if( ( dNow >= dPumpEndMs ) || ( ulStillReads >= portFIBER_MAX_STILL_READS ) )
    {
        vPortFiberPause();
        dNow = prvNowMs();
    }

    return dNow;
}

/*-----------------------------------------------------------*/

/*
 * Idle: no task is ready. Hand over the ticks that are due; if that wakes
 * nobody, leave to the host until the first timeout.
 *
 * This is ESP-IDF's own idle hook, as in port.c.
 */
void esp_vApplicationIdleHook( void )
{
    TickType_t xNext;
    TickType_t xAhead;

    if( prvCatchUpTicks() != pdFALSE )
    {
        taskYIELD();
        return;
    }

    if( xPortHostedNextTimeoutAtOrBelow( configMAX_PRIORITIES, &xNext ) == pdFALSE )
    {
        eWake = WAKE_NEVER;
    }
    else
    {
        xAhead = xNext - xTaskGetTickCount();

        if( ( xAhead == 0 ) || ( xAhead > ( portMAX_DELAY / 2 ) ) )
        {
            eWake = WAKE_NOW;
        }
        else
        {
            eWake = WAKE_AT;
            dWakeAtMs = dTickBaseMs + ( double ) ( ullTicksFed + ( uint64_t ) xAhead ) * ( double ) portTICK_PERIOD_MS;
        }
    }

    prvLeaveTask( prvGetThreadFromTask( xTaskGetCurrentTaskHandle() ), &xHostFiber );

    /* Back in a new pump. */
    if( prvCatchUpTicks() != pdFALSE )
    {
        taskYIELD();
    }
}

/*-----------------------------------------------------------*/

StackType_t * pxPortInitialiseStack( StackType_t * pxTopOfStack,
                                     StackType_t * pxEndOfStack,
                                     TaskFunction_t pxCode,
                                     void * pvParameters )
{
    Thread_t * pxThread;
    uintptr_t uxRecord;
    uintptr_t uxLow;
    uintptr_t uxHigh;

    prvTlsCaptureInitial();

    /* The record at the top of the block, as in port.c. */
    uxRecord = ( uintptr_t ) ( pxTopOfStack + 1 ) - sizeof( Thread_t );
    uxRecord &= ~( ( uintptr_t ) ( portBYTE_ALIGNMENT - 1 ) );
    configASSERT( uxRecord > ( uintptr_t ) pxEndOfStack );
    pxThread = ( Thread_t * ) uxRecord;
    memset( pxThread, 0, sizeof( *pxThread ) );

    pxThread->pxCode = pxCode;
    pxThread->pvParams = pvParameters;

    /* The rest of the block is the C stack when it is large enough (tasks.c
     * has filled it already). */
    uxLow = ( ( uintptr_t ) pxEndOfStack + portFIBER_STACK_ALIGN - 1 ) & ~( ( uintptr_t ) portFIBER_STACK_ALIGN - 1 );
    uxHigh = uxRecord & ~( ( uintptr_t ) portFIBER_STACK_ALIGN - 1 );

    if( ( uxHigh > uxLow ) && ( ( uxHigh - uxLow ) >= portHOSTED_MIN_TASK_STACK_BYTES - sizeof( Thread_t ) - 64 ) )
    {
        pxThread->pucStack = ( uint8_t * ) uxLow;
        pxThread->xStackBytes = uxHigh - uxLow;
    }
    else
    {
        pxThread->pvOwnStack = aligned_alloc( portFIBER_STACK_ALIGN, portHOSTED_MIN_TASK_STACK_BYTES );
        pxThread->pucStack = pxThread->pvOwnStack;
        pxThread->xStackBytes = portHOSTED_MIN_TASK_STACK_BYTES;
    }

    pxThread->pucAsync = aligned_alloc( portFIBER_STACK_ALIGN, portFIBER_ASYNC_STACK_BYTES );

    if( prvTlsBytes() != 0 )
    {
        pxThread->pvTls = malloc( prvTlsBytes() );
    }

    if( ( pxThread->pucStack == NULL ) || ( pxThread->pucAsync == NULL ) ||
        ( ( prvTlsBytes() != 0 ) && ( pxThread->pvTls == NULL ) ) )
    {
        /* The kernel has no way to be told; port.c stops here too when a
         * thread cannot be made. */
        prvFatal( "no memory for a task's stacks", NULL );
    }

    if( pxThread->pvOwnStack != NULL )
    {
        memset( pxThread->pucStack, portFIBER_FILL_BYTE, pxThread->xStackBytes );
    }

    memset( pxThread->pucAsync, portFIBER_FILL_BYTE, portFIBER_ASYNC_STACK_BYTES );

    emscripten_fiber_init( &pxThread->xFiber, prvTaskEntry, pxThread,
                           pxThread->pucStack, pxThread->xStackBytes,
                           pxThread->pucAsync, portFIBER_ASYNC_STACK_BYTES );

    return ( StackType_t * ) pxThread - 1;
}

/*-----------------------------------------------------------*/

BaseType_t xPortStartScheduler( void )
{
    dTickBaseMs = prvNowMs();
    dPumpEndedMs = dTickBaseMs;
    ullTicksFed = 0;
    eWake = WAKE_NOW;
    xSchedulerStarted = pdTRUE;

    /* Out of main() and back to JavaScript, which calls fmrb_edge_pump().
     * Does not return, like every port's. */
    emscripten_exit_with_live_runtime();
}

void vPortEndScheduler( void )
{
    xSchedulerStarted = pdFALSE;
    eWake = WAKE_NEVER;

    if( xInPump != pdFALSE )
    {
        prvLeaveTask( prvGetThreadFromTask( xTaskGetCurrentTaskHandle() ), &xHostFiber );
    }
}

/*-----------------------------------------------------------*/

void vPortEnterCritical( void )
{
    uxCriticalNesting++;
}

void vPortExitCritical( void )
{
    configASSERT( uxCriticalNesting > 0 );
    uxCriticalNesting--;
}

void vPortDisableInterrupts( void )
{
    uxCriticalNesting++;
}

void vPortEnableInterrupts( void )
{
    configASSERT( uxCriticalNesting > 0 );
    uxCriticalNesting--;
}

BaseType_t xPortSetInterruptMask( void )
{
    uxCriticalNesting++;
    return pdTRUE;
}

void vPortClearInterruptMask( BaseType_t xMask )
{
    ( void ) xMask;
    configASSERT( uxCriticalNesting > 0 );
    uxCriticalNesting--;
}

/*-----------------------------------------------------------*/

void vPortYield( void )
{
    TaskHandle_t xFrom;
    Thread_t * pxFrom;
    Thread_t * pxTo;

    ( void ) prvCatchUpTicks();

    vPortEnterCritical();

    xFrom = xTaskGetCurrentTaskHandle();
    pxFrom = prvGetThreadFromTask( xFrom );

    vTaskSwitchContext();

    pxTo = prvGetThreadFromTask( xTaskGetCurrentTaskHandle() );

    /* Before the scheduler runs there is nobody to switch to (a task made
     * ready by main() asks for a yield). */
    if( xInPump != pdFALSE )
    {
        prvCheckStack( pxFrom, xFrom );

        if( prvPumpIsOver() != pdFALSE )
        {
            /* The next pump starts the task just chosen. */
            eWake = WAKE_NOW;
            prvLeaveTask( pxFrom, &xHostFiber );
        }
        else if( pxTo != pxFrom )
        {
            ullSwitches++;
            ulPumpSwitches++;
            prvLeaveTask( pxFrom, &pxTo->xFiber );
        }
        else
        {
            /* Nobody else; count it, so that a task yielding to itself until
             * a stopped clock moves lets the pump end. */
            ulPumpSwitches++;
        }
    }

    vPortExitCritical();
}

/*-----------------------------------------------------------*/

void vPortThreadDying( void * pxTaskToDelete,
                       volatile BaseType_t * pxPendYield )
{
    Thread_t * pxThread = prvGetThreadFromTask( ( TaskHandle_t ) pxTaskToDelete );

    ( void ) pxPendYield;
    pxThread->xDying = pdTRUE;
}

#if ( configTHREAD_LOCAL_STORAGE_DELETE_CALLBACKS == 1 )

/* As in port.c. */
    static void prvRunTlsDeleteCallbacks( TaskHandle_t xTask )
    {
        const BaseType_t xSlots = configNUM_THREAD_LOCAL_STORAGE_POINTERS / 2;
        BaseType_t x;

        for( x = 0; x < xSlots; x++ )
        {
            TlsDeleteCallbackFunction_t pvDelCallback =
                ( TlsDeleteCallbackFunction_t ) pvTaskGetThreadLocalStoragePointer( xTask, x + xSlots );

            if( pvDelCallback != NULL )
            {
                pvDelCallback( ( int ) x, pvTaskGetThreadLocalStoragePointer( xTask, x ) );
            }
        }
    }

#endif /* configTHREAD_LOCAL_STORAGE_DELETE_CALLBACKS */

/*
 * Called by the kernel once the task is off every list and just before its
 * memory is released, always on another task: the kernel leaves a task that
 * deleted itself to idle. The fiber is suspended in prvLeaveTask() or was
 * never started, and dropping it is freeing its stacks.
 */
void vPortCleanUpTCB( void * pxTCB )
{
    Thread_t * pxThread = prvGetThreadFromTask( ( TaskHandle_t ) pxTCB );

    #if ( configTHREAD_LOCAL_STORAGE_DELETE_CALLBACKS == 1 )
        prvRunTlsDeleteCallbacks( ( TaskHandle_t ) pxTCB );
    #endif

    if( pxDeleteHook != NULL )
    {
        pxDeleteHook( ( TaskHandle_t ) pxTCB );
    }

    configASSERT( ( TaskHandle_t ) pxTCB != xTaskGetCurrentTaskHandle() );
    prvCheckStack( pxThread, ( TaskHandle_t ) pxTCB );
    prvNotePeaks( pxThread );

    free( pxThread->pvOwnStack );
    free( pxThread->pucAsync );
    free( pxThread->pvTls );
}

/*-----------------------------------------------------------*/

unsigned long ulPortGetRunTime( void )
{
    return ( unsigned long ) prvNowMs();
}

void vPortSetStackWatchpoint( void * pxStackStart )
{
    ( void ) pxStackStart;
}

/*-----------------------------------------------------------*/

void vApplicationGetIdleTaskMemory( StaticTask_t ** ppxIdleTaskTCBBuffer,
                                    StackType_t ** ppxIdleTaskStackBuffer,
                                    uint32_t * pulIdleTaskStackSize )
{
    static StaticTask_t xIdleTaskTCB;
    static StackType_t uxIdleTaskStack[ configMINIMAL_STACK_SIZE ];

    *ppxIdleTaskTCBBuffer = &xIdleTaskTCB;
    *ppxIdleTaskStackBuffer = uxIdleTaskStack;
    *pulIdleTaskStackSize = configMINIMAL_STACK_SIZE;
}
