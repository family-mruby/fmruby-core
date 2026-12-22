// A file command to the host task and its answer (fmrb_file_transfer_msg.h).

#include "fmrb_file_transfer_msg.h"

#include <string.h>

#include "fmrb_app.h"
#include "fmrb_mem.h"
#include "fmrb_msg.h"

fmrb_err_t fmrb_file_cmd_sync(file_cmd_t *cmd, file_cmd_result_t *out, uint32_t timeout_ms)
{
    uint8_t *data = (cmd->cmd_type == FILE_CMD_TRANSFER) ? cmd->params.transfer.data : NULL;
    memset(out, 0, sizeof(*out));
    out->result = -99;

    file_cmd_result_t *answer = (file_cmd_result_t *)fmrb_reply_new(sizeof(*answer));
    if (!answer) {
        fmrb_sys_free(data);
        return FMRB_ERR_NO_MEMORY;
    }
    answer->result = -99;
    cmd->result = answer;

    fmrb_app_task_context_t *ctx = fmrb_current();
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_FILE_TRANSFER,
        .src_pid = ctx ? ctx->app_id : 0,
        .size = sizeof(file_cmd_t),
    };
    memcpy(msg.data, cmd, sizeof(file_cmd_t));
    fmrb_err_t ret = fmrb_msg_send(PROC_ID_HOST, &msg, 5000);
    if (ret != FMRB_OK) {
        fmrb_reply_discard(answer);
        fmrb_sys_free(data);
        return ret;
    }
    if (!fmrb_reply_wait(answer, timeout_ms)) {
        return FMRB_ERR_TIMEOUT;
    }
    out->result = answer->result;
    out->data = answer->data;
    fmrb_reply_discard(answer);
    return FMRB_OK;
}
