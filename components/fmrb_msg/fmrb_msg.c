#include "fmrb_msg.h"
#include "fmrb_rtos.h"
#include "fmrb_log.h"
#include "fmrb_hal_time.h"
#include "fmrb_attr.h"
#include <string.h>
#ifndef CONFIG_IDF_TARGET_LINUX
#include "esp_heap_caps.h"
#endif

static const char *TAG = "fmrb_msg";

// Registry entry for each task's message queue
typedef struct {
    fmrb_queue_t queue;               // FreeRTOS queue handle
    bool registered;                   // Whether this entry is in use
    uint32_t message_size;             // Size of messages in this queue
    fmrb_msg_queue_stats_t stats;     // Statistics
#ifndef CONFIG_IDF_TARGET_LINUX
    uint8_t *storage;                  // PSRAM item storage (NULL = dynamic queue)
    StaticQueue_t *qbuf;               // internal-RAM control block for the static queue
#endif
} msg_queue_entry_t;

/* Message-queue storage lives in PSRAM: every fmrb_msg send/receive in the
 * codebase runs in task context (no *FromISR sender exists -- verified
 * 2026-08-02), so the item area is only ever touched by the queue's own
 * memcpy, which PSRAM handles fine at our rates (a GFX flood is a few
 * hundred 188 B messages per second). The 128-slot host queue alone is
 * 24 KB of internal RAM otherwise, plus ~6 KB per app queue
 * (doc/reference/internal_ram_budget.md). The control block stays in internal RAM
 * (touched on every op, and small). Falls back to a plain dynamic queue
 * when PSRAM is absent. If a FromISR sender is ever introduced, it will
 * still work (the queue API allows it) but revisit the placement note. */
static fmrb_queue_t msg_queue_alloc(msg_queue_entry_t *e, uint32_t len, uint32_t item_size)
{
#ifndef CONFIG_IDF_TARGET_LINUX
    uint8_t *storage = heap_caps_malloc((size_t)len * item_size, MALLOC_CAP_SPIRAM);
    StaticQueue_t *qbuf = heap_caps_malloc(sizeof(StaticQueue_t),
                                           MALLOC_CAP_INTERNAL | MALLOC_CAP_8BIT);
    if (storage && qbuf) {
        fmrb_queue_t q = xQueueCreateStatic(len, item_size, storage, qbuf);
        if (q) {
            e->storage = storage;
            e->qbuf = qbuf;
            return q;
        }
    }
    heap_caps_free(storage);
    heap_caps_free(qbuf);
    e->storage = NULL;
    e->qbuf = NULL;
#endif
    return fmrb_queue_create(len, item_size);
}

static void msg_queue_free(msg_queue_entry_t *e)
{
    if (e->queue != NULL) {
        fmrb_queue_delete(e->queue);
        e->queue = NULL;
    }
#ifndef CONFIG_IDF_TARGET_LINUX
    heap_caps_free(e->storage);
    heap_caps_free(e->qbuf);
    e->storage = NULL;
    e->qbuf = NULL;
#endif
}

// Global registry. It lives in PSRAM (324 B of internal RAM on the S3 back,
// doc/archive/launcher_curation/report/m1.md): it holds only handles, pointers,
// flags and counters, never a FreeRTOS object itself (the StaticQueue_t is
// the separate internal-RAM qbuf above), and it is read and written only in
// task context under g_registry_lock (no ISR touches it; see the note on
// msg_queue_alloc). A task never runs while the flash cache is off, so the
// placement is safe on both chips. Zeroed by fmrb_msg_init as before.
FMRB_EXT_RAM_BSS_ATTR static msg_queue_entry_t g_msg_queues[FMRB_MAX_APPS];
static fmrb_semaphore_t g_registry_lock = NULL;
static bool g_initialized = false;

// Default queue configuration
static const fmrb_msg_queue_config_t DEFAULT_CONFIG = {
    .queue_length = FMRB_DEFAULT_MSG_QUEUE_LEN,
    .message_size = sizeof(fmrb_msg_t)
};

/**
 * @brief Initialize the message queue registry
 */
fmrb_err_t fmrb_msg_init(void)
{
    if (g_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    // Create registry lock
    g_registry_lock = fmrb_semaphore_create_mutex();
    if (g_registry_lock == NULL) {
        return FMRB_ERR_NO_MEMORY;
    }

    // Initialize all entries
    memset(g_msg_queues, 0, sizeof(g_msg_queues));
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        g_msg_queues[i].registered = false;
        g_msg_queues[i].queue = NULL;
    }

    g_initialized = true;
    return FMRB_OK;
}

/**
 * @brief Deinitialize the message queue registry
 */
void fmrb_msg_deinit(void)
{
    if (!g_initialized) {
        return;
    }

    // Delete all queues
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        if (g_msg_queues[i].registered && g_msg_queues[i].queue != NULL) {
            fmrb_queue_delete(g_msg_queues[i].queue);
            g_msg_queues[i].queue = NULL;
            g_msg_queues[i].registered = false;
        }
    }

    // Delete lock
    if (g_registry_lock != NULL) {
        fmrb_semaphore_delete(g_registry_lock);
        g_registry_lock = NULL;
    }

    g_initialized = false;
}

/**
 * @brief Create and register a message queue for a task
 */
fmrb_err_t fmrb_msg_create_queue(fmrb_proc_id_t task_id,
                                      const fmrb_msg_queue_config_t *config)
{
    if (!g_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    if (task_id < 0 || task_id >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    // Use default config if not provided
    if (config == NULL) {
        config = &DEFAULT_CONFIG;
    }

    // Validate config
    if (config->queue_length == 0 || config->message_size == 0) {
        return FMRB_ERR_INVALID_PARAM;
    }

    // Lock registry
    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }

    fmrb_err_t result = FMRB_OK;

    // Check if already registered
    if (g_msg_queues[task_id].registered) {
        result = FMRB_ERR_INVALID_STATE;
        goto cleanup;
    }

    // Create queue (item storage in PSRAM, see msg_queue_alloc)
    fmrb_queue_t queue = msg_queue_alloc(&g_msg_queues[task_id],
                                         config->queue_length, config->message_size);
    if (queue == NULL) {
        result = FMRB_ERR_NO_MEMORY;
        goto cleanup;
    }

    // Register queue
    g_msg_queues[task_id].queue = queue;
    g_msg_queues[task_id].registered = true;
    g_msg_queues[task_id].message_size = config->message_size;
    memset(&g_msg_queues[task_id].stats, 0, sizeof(fmrb_msg_queue_stats_t));

cleanup:
    fmrb_semaphore_give(g_registry_lock);
    return result;
}

/**
 * @brief Delete a task's message queue
 */
fmrb_err_t fmrb_msg_delete_queue(fmrb_proc_id_t task_id)
{
    if (!g_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    if (task_id < 0 || task_id >= FMRB_MAX_APPS) {
        return FMRB_ERR_INVALID_PARAM;
    }

    // Lock registry
    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }

    fmrb_err_t result = FMRB_OK;

    if (!g_msg_queues[task_id].registered) {
        result = FMRB_ERR_NOT_FOUND;
        goto cleanup;
    }

    // Delete queue (also releases the static storage, if any)
    msg_queue_free(&g_msg_queues[task_id]);

    g_msg_queues[task_id].registered = false;

cleanup:
    fmrb_semaphore_give(g_registry_lock);
    return result;
}

/**
 * @brief Send a message to a task's queue
 */
fmrb_err_t fmrb_msg_send(fmrb_proc_id_t dest_task_id,
                              const fmrb_msg_t *msg,
                              uint32_t timeout_ms)
{
    if (!g_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    if (dest_task_id < 0 || dest_task_id >= FMRB_MAX_APPS || msg == NULL) {
        return FMRB_ERR_INVALID_PARAM;
    }

    // Lock registry for read
    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }

    // Check if queue exists
    if (!g_msg_queues[dest_task_id].registered) {
        fmrb_semaphore_give(g_registry_lock);
        FMRB_LOGW(TAG, "msg_send DROPPED: dest=%d queue not registered, type=%d, src=%d",
                  dest_task_id, msg->type, msg->src_pid);
        return FMRB_ERR_NOT_FOUND;
    }

    fmrb_queue_t queue = g_msg_queues[dest_task_id].queue;
    fmrb_semaphore_give(g_registry_lock);

    // Send to queue (outside lock to avoid blocking other operations)
    fmrb_tick_t ticks = (timeout_ms == UINT32_MAX) ? FMRB_TICK_MAX : FMRB_MS_TO_TICKS(timeout_ms);
    fmrb_base_type_t send_result = fmrb_queue_send(queue, msg, ticks);

    // Update statistics
    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) == FMRB_TRUE) {
        if (send_result == FMRB_TRUE) {
            g_msg_queues[dest_task_id].stats.messages_sent++;
        } else {
            g_msg_queues[dest_task_id].stats.send_failures++;
        }
        fmrb_semaphore_give(g_registry_lock);
    }

    if (send_result != FMRB_TRUE) {
        // Log OUTSIDE the registry lock and rate-limited: every task on
        // both cores serializes on that lock, and a synchronous ~6ms UART
        // line per timeout inside it turned queue congestion into a
        // system-wide logging convoy. One line per second is enough to
        // see a jam and names the direction it started in.
        static uint32_t s_last_timeout_log_ms = 0;
        static uint32_t s_suppressed = 0;
        uint32_t now_ms = (uint32_t)fmrb_hal_time_get_ms();
        if (now_ms - s_last_timeout_log_ms >= 1000) {
            FMRB_LOGW(TAG, "msg_send TIMEOUT: dest=%d, type=%d, src=%d, waiting=%u (+%u suppressed)",
                     dest_task_id, msg->type, msg->src_pid,
                     (unsigned)uxQueueMessagesWaiting(queue),
                     (unsigned)s_suppressed);
            s_last_timeout_log_ms = now_ms;
            s_suppressed = 0;
        } else {
            s_suppressed++;
        }
    }

    return (send_result == FMRB_TRUE) ? FMRB_OK : FMRB_ERR_TIMEOUT;
}

/**
 * @brief Receive a message from a task's queue
 */
fmrb_err_t fmrb_msg_receive(fmrb_proc_id_t task_id,
                                 fmrb_msg_t *msg,
                                 uint32_t timeout_ms)
{
    if (!g_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    if (task_id < 0 || task_id >= FMRB_MAX_APPS || msg == NULL) {
        return FMRB_ERR_INVALID_PARAM;
    }

    // Lock registry for read
    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }

    // Check if queue exists
    if (!g_msg_queues[task_id].registered) {
        fmrb_semaphore_give(g_registry_lock);
        return FMRB_ERR_NOT_FOUND;
    }

    fmrb_queue_t queue = g_msg_queues[task_id].queue;
    fmrb_semaphore_give(g_registry_lock);

    // Receive from queue (outside lock to avoid blocking)
    fmrb_tick_t ticks = (timeout_ms == UINT32_MAX) ? FMRB_TICK_MAX : FMRB_MS_TO_TICKS(timeout_ms);
    fmrb_base_type_t recv_result = fmrb_queue_receive(queue, msg, ticks);

    // Update statistics
    if (recv_result == FMRB_TRUE) {
        if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) == FMRB_TRUE) {
            g_msg_queues[task_id].stats.messages_received++;
            fmrb_semaphore_give(g_registry_lock);
        }
    }

    return (recv_result == FMRB_TRUE) ? FMRB_OK : FMRB_ERR_TIMEOUT;
}

/**
 * @brief Broadcast a message to all registered task queues
 */
int fmrb_msg_broadcast(const fmrb_msg_t *msg, uint32_t timeout_ms)
{
    if (!g_initialized || msg == NULL) {
        return 0;
    }

    int success_count = 0;
    fmrb_tick_t ticks = (timeout_ms == UINT32_MAX) ? FMRB_TICK_MAX : FMRB_MS_TO_TICKS(timeout_ms);

    // Lock registry
    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
        return 0;
    }

    // Send to all registered queues
    for (int i = 0; i < FMRB_MAX_APPS; i++) {
        if (g_msg_queues[i].registered && g_msg_queues[i].queue != NULL) {
            fmrb_queue_t queue = g_msg_queues[i].queue;

            // Send without blocking the registry for too long
            fmrb_semaphore_give(g_registry_lock);
            fmrb_base_type_t result = fmrb_queue_send(queue, msg, ticks);

            // Re-lock to update stats and continue iteration
            if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
                break;
            }

            if (result == FMRB_TRUE) {
                success_count++;
                g_msg_queues[i].stats.messages_sent++;
            } else {
                g_msg_queues[i].stats.send_failures++;
            }
        }
    }

    fmrb_semaphore_give(g_registry_lock);
    return success_count;
}

bool fmrb_msg_registry_lock(void)
{
    if (!g_initialized || !g_registry_lock) {
        return false;
    }
    return fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) == FMRB_TRUE;
}

void fmrb_msg_registry_unlock(bool taken)
{
    if (taken) {
        fmrb_semaphore_give(g_registry_lock);
    }
}

/**
 * @brief Check if a task has a registered queue
 */
bool fmrb_msg_queue_exists(fmrb_proc_id_t task_id)
{
    if (!g_initialized || task_id < 0 || task_id >= FMRB_MAX_APPS) {
        return false;
    }

    bool exists = false;

    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) == FMRB_TRUE) {
        exists = g_msg_queues[task_id].registered;
        fmrb_semaphore_give(g_registry_lock);
    }

    return exists;
}

/**
 * @brief Get queue statistics for a task
 */
fmrb_err_t fmrb_msg_get_stats(fmrb_proc_id_t task_id,
                                   fmrb_msg_queue_stats_t *stats)
{
    if (!g_initialized) {
        return FMRB_ERR_INVALID_STATE;
    }

    if (task_id < 0 || task_id >= FMRB_MAX_APPS || stats == NULL) {
        return FMRB_ERR_INVALID_PARAM;
    }

    if (fmrb_semaphore_take(g_registry_lock, FMRB_TICK_MAX) != FMRB_TRUE) {
        return FMRB_ERR_TIMEOUT;
    }

    fmrb_err_t result = FMRB_OK;

    if (!g_msg_queues[task_id].registered) {
        result = FMRB_ERR_NOT_FOUND;
    } else {
        memcpy(stats, &g_msg_queues[task_id].stats, sizeof(fmrb_msg_queue_stats_t));
        // Note: current_waiting would require FreeRTOS queue inspection APIs
        // which are not always available. Set to 0 for now.
        stats->current_waiting = 0;
    }

    fmrb_semaphore_give(g_registry_lock);
    return result;
}
