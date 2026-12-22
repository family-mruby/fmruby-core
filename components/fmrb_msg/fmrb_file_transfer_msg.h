#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "fmrb_err.h"
#include "fmrb_reply.h"

#ifdef __cplusplus
extern "C" {
#endif

// File transfer command types (internal message between app task and host_task)
typedef enum {
    FILE_CMD_TRANSFER = 0,  // Transfer file to graphics-audio LittleFS
    FILE_CMD_STATUS,        // Check if file exists on graphics-audio
    FILE_CMD_DELETE,        // Delete file on graphics-audio
    FILE_CMD_RMDIR,         // Recursively delete a directory (cache root only)
} file_cmd_type_t;

// The answer to a file command. The one a file_cmd_t points to is a heap block
// of fmrb_reply_new; the host task fills it in and calls fmrb_reply_done on it.
typedef struct {
    fmrb_reply_t reply;         // first: the block is waited for through it
    int32_t result;             // Result code (set by host_task: 0=success, <0=error)
    union {
        struct {
            uint8_t exists;     // 0=not found, 1=exists
            uint32_t file_size;
            uint32_t checksum;  // CRC32
        } status;
        struct {
            uint32_t deleted_count;
            uint8_t  remote_status;  // Mirrors fmrb_link_file_transfer_rmdir_resp_t.status
        } rmdir;
    } data;
} file_cmd_result_t;

// File transfer command structure
// Fits within FMRB_MAX_MSG_PAYLOAD_SIZE (160 bytes)
typedef struct {
    file_cmd_type_t cmd_type;
    file_cmd_result_t *result;  // Where the answer goes, or NULL when nobody waits
    uint16_t path_len;
    char path[120];             // Destination path on graphics-audio
    union {
        struct {
            uint8_t *data;      // Heap-allocated file data (ownership -> host_task)
            uint32_t data_len;  // File data size in bytes
        } transfer;
    } params;
} file_cmd_t;

/**
 * @brief Send a file command to the host task and wait for its answer.
 *
 * FILE_CMD_TRANSFER's data (fmrb_sys_malloc) is taken over in every case, a
 * failure to send included.
 *
 * @param out Filled in with the answer; result is negative when there is none.
 * @return FMRB_OK when the host task answered (out->result says how it went).
 */
fmrb_err_t fmrb_file_cmd_sync(file_cmd_t *cmd, file_cmd_result_t *out, uint32_t timeout_ms);

#ifdef __cplusplus
}
#endif
