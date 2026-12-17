/*
 * freertos_tasks_c_additions.h - the hosted port's additions to tasks.c.
 *
 * tasks.c includes this file at its end (configINCLUDE_FREERTOS_TASK_C_ADDITIONS_H),
 * so what is defined here can read the kernel's private state without the
 * vendored kernel being edited. hosted/port comes before vendor/freertos_idf
 * on the include path, so this file is the one found; it takes ESP-IDF's own
 * additions in first and adds the port's after them.
 *
 * Like the vendored file it stands in for, it is a source file included by
 * tasks.c and must not be included by anything else.
 */

#include "../vendor/freertos_idf/freertos_tasks_c_additions.h"

/*
 * The first blocked task at or below a priority to time out: the tick it is
 * due at (pdFALSE when no such task waits on a timeout). The delayed list is
 * kept in wake order, so the walk stops at the first match; it holds a few
 * dozen tasks at most. Read by the idle hook only, while no task runs, so no
 * lock is needed (hosted/port/port.c). The overflow list (wake ticks past a
 * tick-count wrap) is not looked at: those are 49 days away.
 */
BaseType_t xPortHostedNextTimeoutAtOrBelow( UBaseType_t uxMaxPriority,
                                            TickType_t * pxTick )
{
    const ListItem_t * pxItem;
    const ListItem_t * pxEnd;

    pxEnd = listGET_END_MARKER( pxDelayedTaskList );

    for( pxItem = listGET_HEAD_ENTRY( pxDelayedTaskList ); pxItem != pxEnd; pxItem = listGET_NEXT( pxItem ) )
    {
        const TCB_t * pxTCB = listGET_LIST_ITEM_OWNER( pxItem );

        if( pxTCB->uxPriority <= uxMaxPriority )
        {
            *pxTick = listGET_LIST_ITEM_VALUE( pxItem );
            return pdTRUE;
        }
    }

    return pdFALSE;
}
