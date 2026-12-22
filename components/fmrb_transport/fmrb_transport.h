#pragma once

#include "fmrb_link_protocol.h"
#include "fmrb_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// Timeout constants for fmrb_transport_send()
#define FMRB_TRANSPORT_TIMEOUT_DEFAULT  (-1)  // Use config default (ctx->config.timeout_ms)
#define FMRB_TRANSPORT_TIMEOUT_FOREVER  (0)   // Wait forever (no timeout)

// Transport handle
#ifndef FMRB_TRANSPORT_HANDLE_DEFINED
#define FMRB_TRANSPORT_HANDLE_DEFINED
typedef void* fmrb_transport_handle_t;
#endif

// Transport configuration
typedef struct {
    uint32_t timeout_ms;
    bool enable_retransmit;
    uint8_t max_retries;
    uint16_t window_size;
} fmrb_transport_config_t;

// Message callback (for register_callback)
typedef void (*fmrb_transport_callback_t)(uint8_t type, uint8_t seq, uint8_t sub_cmd,
                                          const uint8_t *payload, uint32_t payload_len,
                                          void *user_data);

// Response callback for send_async (invoked in host_task context)
typedef void (*fmrb_transport_response_cb_t)(uint8_t status,
                                             const uint8_t *payload,
                                             uint32_t payload_len,
                                             void *user_data);

/**
 * @brief Initialize IPC transport
 * @param config Transport configuration
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_init(const fmrb_transport_config_t *config);

/**
 * @brief Deinitialize IPC transport
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_deinit(void);

/**
 * @brief Send message with automatic sequence numbering and retransmission
 * @param link_type Link type (FMRB_LINK_TYPE_CONTROL, FMRB_LINK_TYPE_GRAPHICS, etc.)
 * @param sub_cmd Sub-command within the link type
 * @param payload Payload data
 * @param payload_len Payload length
 * @param timeout_ms ACK timeout in milliseconds (>0: specified value, 0: no timeout, <0: use default)
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_send(uint8_t link_type,
                                uint8_t sub_cmd,
                                const uint8_t *payload,
                                uint32_t payload_len,
                                int32_t timeout_ms);

// Batch entry for fmrb_transport_send_batch()
typedef struct {
    uint8_t link_type;
    uint8_t sub_cmd;
    const uint8_t *payload;
    uint32_t payload_len;
} fmrb_transport_batch_entry_t;

/**
 * @brief Send multiple messages in batch (packed into minimal SPI frames)
 * @param entries Array of batch entries (each entry has its own link_type)
 * @param entry_count Number of entries
 * @param timeout_ms ACK timeout in milliseconds (>0: specified value, 0: no timeout, <0: use default)
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_send_batch(const fmrb_transport_batch_entry_t *entries,
                                      size_t entry_count,
                                      int32_t timeout_ms);

/**
 * @brief Send message asynchronously with callback on response
 *
 * Sends with ACK_REQUIRED flag. When the response arrives (processed by
 * fmrb_transport_process()), the callback is invoked in the host_task context.
 * The callback MUST NOT perform blocking operations.
 *
 * @param link_type Link type
 * @param sub_cmd Sub-command
 * @param payload Payload data
 * @param payload_len Payload length
 * @param callback Response callback (invoked in host_task context)
 * @param user_data User data passed to callback
 * @param timeout_ms With no response within this time the slot is freed and the
 *        callback is told (status 1, no payload). Once this function has
 *        returned FMRB_OK the callback is called exactly once.
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_send_async(uint8_t link_type,
                                      uint8_t sub_cmd,
                                      const uint8_t *payload,
                                      uint32_t payload_len,
                                      fmrb_transport_response_cb_t callback,
                                      void *user_data,
                                      uint32_t timeout_ms);

/**
 * @brief Send message synchronously and wait for ACK
 *
 * Built on top of send_async + semaphore. Blocks the calling task until
 * response arrives or timeout. MUST NOT be called from host_task.
 *
 * @param link_type Link type
 * @param sub_cmd Sub-command
 * @param payload Payload data
 * @param payload_len Payload length
 * @param response_payload Buffer for response payload (optional)
 * @param response_len Pointer to response length (optional)
 * @param timeout_ms Timeout in milliseconds
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_send_sync(uint8_t link_type,
                                     uint8_t sub_cmd,
                                     const uint8_t *payload,
                                     uint32_t payload_len,
                                     uint8_t *response_payload,
                                     uint32_t *response_len,
                                     uint32_t timeout_ms);

/**
 * @brief Register callback for specific message type
 * @param msg_type Message type to listen for
 * @param callback Callback function
 * @param user_data User data passed to callback
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_register_callback(uint8_t msg_type,
                                             fmrb_transport_callback_t callback,
                                             void *user_data);

/**
 * @brief Unregister callback for message type
 * @param msg_type Message type
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_unregister_callback(uint8_t msg_type);

/**
 * @brief Process incoming messages (should be called regularly)
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_transport_process(void);

/**
 * @brief Get transport handle (for backward compatibility)
 * @return Transport handle or NULL if not initialized
 */
fmrb_transport_handle_t fmrb_transport_get_handle(void);

/**
 * @brief Check protocol version with remote
 * @param timeout_ms Timeout in milliseconds
 * @return FMRB_OK on success (version matched), error code otherwise
 */
fmrb_err_t fmrb_transport_check_version(uint32_t timeout_ms);

/**
 * @brief Check Graphics-Audio firmware version with remote
 * @param timeout_ms Timeout in milliseconds
 * @return FMRB_OK on success (GA version matched FMRB_GA_VERSION), error code otherwise
 */
fmrb_err_t fmrb_transport_check_ga_version(uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
