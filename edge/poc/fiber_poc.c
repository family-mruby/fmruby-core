/*
 * fiber_poc.c - checks of what only the fiber port has (hosted/port/
 * port_fiber.c), beside wasm/poc/poc_main.c, which tests the kernel on it:
 * setjmp/longjmp around task switches, stacks given back, thread-local
 * variables per task, a pump that ends in the middle of a busy task, and the
 * cost of a switch. Same output format (rake edge:poc reads it).
 */

#include <errno.h>
#include <malloc.h>
#include <setjmp.h>
#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <emscripten/emscripten.h>

#include "FreeRTOS.h"
#include "task.h"
#include "semphr.h"

#include "port_fiber.h"

#define MAIN_PRIO    ( 10 )

static int iChecksRun;
static int iChecksPassed;

static void prvCheck( const char * pcName, int iOk, const char * pcFormat, ... )
{
    va_list xArgs;

    iChecksRun++;
    iChecksPassed += iOk ? 1 : 0;
    printf( "%s %s - ", iOk ? "PASS" : "FAIL", pcName );
    va_start( xArgs, pcFormat );
    vprintf( pcFormat, xArgs );
    va_end( xArgs );
    printf( "\n" );
    fflush( stdout );
}

/*-----------------------------------------------------------
 * 1. setjmp / longjmp with task switches in between, several tasks at once.
 *    mruby raises this way: MRB_TRY around calls that block, and a longjmp
 *    from a frame that was unwound and rewound since the setjmp.
 *----------------------------------------------------------*/

#define JMP_TASKS     ( 4 )
#define JMP_ROUNDS    ( 50 )

typedef struct
{
    jmp_buf xBuf;
    int iId;
    int iCaught;
    int iWrong;
    int iDone;
} JmpTask_t;

static JmpTask_t xJmpTasks[ JMP_TASKS ];

typedef void ( * Raiser_t )( JmpTask_t *, int, int );

static void prvRaiseDeep( JmpTask_t * pxTask, int iDepth, int iValue )
{
    /* Through a pointer, as method calls are in the VM. */
    static volatile Raiser_t pxNext = prvRaiseDeep;

    vTaskDelay( ( pxTask->iId + iDepth ) % 2 );

    if( iDepth == 0 )
    {
        longjmp( pxTask->xBuf, iValue );
    }

    pxNext( pxTask, iDepth - 1, iValue );
    pxTask->iWrong++; /* never comes back */
}

static void prvJmpTask( void * pvParams )
{
    JmpTask_t * pxTask = pvParams;
    volatile int i;

    for( i = 0; i < JMP_ROUNDS; i++ )
    {
        volatile int iLocal = i * 7 + pxTask->iId;
        int iGot = setjmp( pxTask->xBuf );

        if( iGot == 0 )
        {
            prvRaiseDeep( pxTask, 5, i + 1 );
        }

        if( ( iGot == i + 1 ) && ( iLocal == i * 7 + pxTask->iId ) )
        {
            pxTask->iCaught++;
        }
        else
        {
            pxTask->iWrong++;
        }

        taskYIELD();
    }

    pxTask->iDone = 1;
    vTaskDelete( NULL );
}

static void prvTestLongjmp( void )
{
    int i;
    int iCaught = 0;
    int iWrong = 0;
    int iDone = 0;

    for( i = 0; i < JMP_TASKS; i++ )
    {
        xJmpTasks[ i ].iId = i;
        ( void ) xTaskCreate( prvJmpTask, "jmp", 8192, &xJmpTasks[ i ], MAIN_PRIO - 1, NULL );
    }

    for( i = 0; ( i < 200 ) && ( iDone < JMP_TASKS ); i++ )
    {
        int k;

        vTaskDelay( pdMS_TO_TICKS( 20 ) );

        for( k = 0, iDone = 0; k < JMP_TASKS; k++ )
        {
            iDone += xJmpTasks[ k ].iDone;
        }
    }

    for( i = 0; i < JMP_TASKS; i++ )
    {
        iCaught += xJmpTasks[ i ].iCaught;
        iWrong += xJmpTasks[ i ].iWrong;
    }

    prvCheck( "longjmp_across_switches",
              ( iDone == JMP_TASKS ) && ( iCaught == JMP_TASKS * JMP_ROUNDS ) && ( iWrong == 0 ),
              "%d of %d caught, %d wrong, %d of %d tasks finished",
              iCaught, JMP_TASKS * JMP_ROUNDS, iWrong, iDone, JMP_TASKS );
}

/*-----------------------------------------------------------
 * 2. Stacks are given back: tasks that delete themselves, tasks deleted
 *    while blocked, and tasks deleted before they ever ran.
 *----------------------------------------------------------*/

#define CHURN_ROUNDS    ( 300 )

static volatile int iChurnRan;

static void prvSelfDelete( void * pvParams )
{
    ( void ) pvParams;
    iChurnRan++;
    vTaskDelete( NULL );
}

static void prvBlockForever( void * pvParams )
{
    ( void ) pvParams;
    iChurnRan++;

    for( ; ; )
    {
        ( void ) ulTaskNotifyTake( pdTRUE, portMAX_DELAY );
    }
}

static void prvChurnOnce( void )
{
    TaskHandle_t xBlocked;
    TaskHandle_t xNeverRan;

    ( void ) xTaskCreate( prvSelfDelete, "self", 4096, NULL, MAIN_PRIO + 1, NULL );
    ( void ) xTaskCreate( prvBlockForever, "blocked", 100 * 1024, NULL, MAIN_PRIO + 1, &xBlocked );
    ( void ) xTaskCreate( prvBlockForever, "never", 4096, NULL, MAIN_PRIO - 1, &xNeverRan );
    vTaskDelete( xNeverRan );
    vTaskDelete( xBlocked );
    vTaskDelay( 1 ); /* idle reaps the first */
}

static void prvTestChurn( void )
{
    size_t xBefore;
    size_t xAfter;
    int i;

    for( i = 0; i < 5; i++ )
    {
        prvChurnOnce();
    }

    iChurnRan = 0;
    xBefore = mallinfo().uordblks;

    for( i = 0; i < CHURN_ROUNDS; i++ )
    {
        prvChurnOnce();
    }

    xAfter = mallinfo().uordblks;
    prvCheck( "stacks_given_back", ( xAfter == xBefore ) && ( iChurnRan == CHURN_ROUNDS * 2 ),
              "%d tasks made and deleted, heap in use %u -> %u, %d ran (want %d)",
              CHURN_ROUNDS * 3, ( unsigned ) xBefore, ( unsigned ) xAfter,
              iChurnRan, CHURN_ROUNDS * 2 );
}

/*-----------------------------------------------------------
 * 3. __thread and errno belong to the task
 *----------------------------------------------------------*/

static __thread int iThreadLocal = 42;
static volatile int iTlsWrong;
static volatile int iTlsDone;

static void prvTlsTask( void * pvParams )
{
    int iId = ( int ) ( intptr_t ) pvParams;
    int i;

    if( iThreadLocal != 42 )
    {
        iTlsWrong++;
    }

    for( i = 0; i < 20; i++ )
    {
        iThreadLocal = iId * 1000 + i;
        errno = iId;
        vTaskDelay( 1 );

        if( ( iThreadLocal != iId * 1000 + i ) || ( errno != iId ) )
        {
            iTlsWrong++;
        }
    }

    iTlsDone++;
    vTaskDelete( NULL );
}

static void prvTestThreadLocal( void )
{
    int i;

    iThreadLocal = 7;

    for( i = 1; i <= 3; i++ )
    {
        ( void ) xTaskCreate( prvTlsTask, "tls", 8192, ( void * ) ( intptr_t ) i, MAIN_PRIO - 1, NULL );
    }

    vTaskDelay( pdMS_TO_TICKS( 200 ) );
    prvCheck( "thread_local_per_task", ( iTlsWrong == 0 ) && ( iTlsDone == 3 ) && ( iThreadLocal == 7 ),
              "%d wrong values, %d tasks finished, this task's is %d (want 7)",
              iTlsWrong, iTlsDone, iThreadLocal );
}

/*-----------------------------------------------------------
 * 4. A busy task lets the pump end: one that only looks at the clock, and
 *    one that only yields. With a stopped clock neither would ever finish
 *    without that.
 *----------------------------------------------------------*/

static void prvTestBusyTask( void )
{
    double dUntil = dPortFiberPollClockMs() + 120.0;
    uint64_t ullBefore = ullPortFiberPauses();
    TickType_t xUntil;

    while( dPortFiberPollClockMs() < dUntil )
    {
    }

    prvCheck( "busy_on_the_clock", ullPortFiberPauses() > ullBefore,
              "waited 120 ms by reading the clock, %u pauses",
              ( unsigned ) ( ullPortFiberPauses() - ullBefore ) );

    xUntil = xTaskGetTickCount() + pdMS_TO_TICKS( 120 );

    while( ( long ) ( xTaskGetTickCount() - xUntil ) < 0 )
    {
        taskYIELD();
    }

    prvCheck( "busy_yielding", 1, "waited 120 ms by yielding" );
}

/*-----------------------------------------------------------
 * 5. The cost of a switch: two tasks waking each other, and the same with
 *    twenty frames on each stack.
 *----------------------------------------------------------*/

#define PING_ROUNDS    ( 20000 )

static TaskHandle_t xPingPeer;
static TaskHandle_t xPingMain;

static __attribute__( ( noinline ) ) uint32_t prvDeepTake( int iDepth, int iRounds, TaskHandle_t xOther )
{
    volatile uint32_t ulPad[ 4 ];

    ulPad[ 0 ] = ( uint32_t ) iDepth;

    if( iDepth > 0 )
    {
        return prvDeepTake( iDepth - 1, iRounds, xOther ) + ulPad[ 0 ];
    }

    while( iRounds-- > 0 )
    {
        ( void ) ulTaskNotifyTake( pdTRUE, portMAX_DELAY );
        xTaskNotifyGive( xOther );
    }

    return ulPad[ 0 ];
}

static void prvPingTask( void * pvParams )
{
    ( void ) prvDeepTake( ( int ) ( intptr_t ) pvParams, PING_ROUNDS + 1, xPingMain );
    vTaskDelete( NULL );
}

static void prvMeasureSwitch( int iDepth )
{
    uint64_t ullBefore;
    uint64_t ullCount;
    double dStart;
    double dMs;

    xPingMain = xTaskGetCurrentTaskHandle();
    ( void ) xTaskCreate( prvPingTask, "ping", 8192, ( void * ) ( intptr_t ) iDepth, MAIN_PRIO, &xPingPeer );

    ullBefore = ullPortFiberSwitches();
    dStart = emscripten_get_now();
    xTaskNotifyGive( xPingPeer );
    ( void ) prvDeepTake( iDepth, PING_ROUNDS, xPingPeer );
    ( void ) ulTaskNotifyTake( pdTRUE, portMAX_DELAY );
    dMs = emscripten_get_now() - dStart;
    ullCount = ullPortFiberSwitches() - ullBefore;
    vTaskDelay( 2 );

    printf( "POC SWITCH depth=%d switches=%u ms=%.1f us_per_switch=%.2f\n", iDepth,
            ( unsigned ) ullCount, dMs, dMs * 1000.0 / ( double ) ullCount );
}

/*-----------------------------------------------------------*/

static void prvPocTask( void * pvParams )
{
    PortFiberStackInfo_t xInfo;

    ( void ) pvParams;
    prvTestLongjmp();
    prvTestChurn();
    prvTestThreadLocal();
    prvTestBusyTask();
    prvMeasureSwitch( 0 );
    prvMeasureSwitch( 20 );

    vPortFiberStackInfo( NULL == xPingMain ? xTaskGetCurrentTaskHandle() : xPingMain, &xInfo );
    prvCheck( "stack_measured",
              ( xInfo.ulStackUsed > 0 ) && ( xInfo.ulStackUsed < xInfo.ulStackBytes ) &&
              ( xInfo.ulAsyncUsed > 0 ) && ( xInfo.ulAsyncUsed < xInfo.ulAsyncBytes ),
              "C stack %u of %u, Asyncify stack %u of %u",
              ( unsigned ) xInfo.ulStackUsed, ( unsigned ) xInfo.ulStackBytes,
              ( unsigned ) xInfo.ulAsyncUsed, ( unsigned ) xInfo.ulAsyncBytes );

    printf( "POC RESULT: %d/%d\n", iChecksPassed, iChecksRun );
    fflush( stdout );
    emscripten_force_exit( ( iChecksPassed == iChecksRun ) ? 0 : 1 );
}

int main( void )
{
    ( void ) xTaskCreate( prvPocTask, "poc", 131072, NULL, MAIN_PRIO, NULL );
    vTaskStartScheduler();
    return 1;
}
