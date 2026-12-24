// App errors: the last error kept for the kernel's dialog, the messages that
// tell the kernel an app failed or started, and the end of an mruby program.

#include "fmrb_app_internal.h"

static const char *TAG = "fmrb_app";

static char s_last_error_name[32] = {0};
#ifndef CONFIG_IDF_TARGET_LINUX
FMRB_EXT_RAM_BSS_ATTR char s_last_error_msg[FMRB_ERROR_BUF_SIZE];
#else
char s_last_error_msg[FMRB_ERROR_BUF_SIZE];
#endif

#define FMRB_ERROR_PATH_SIZE 128
#ifndef CONFIG_IDF_TARGET_LINUX
FMRB_EXT_RAM_BSS_ATTR static char s_last_error_path[FMRB_ERROR_PATH_SIZE];
FMRB_EXT_RAM_BSS_ATTR static int s_last_error_line;
#else
static char s_last_error_path[FMRB_ERROR_PATH_SIZE];
static int s_last_error_line;
#endif

const char* fmrb_app_get_last_error_name(void) { return s_last_error_name; }
const char* fmrb_app_get_last_error_path(void) { return s_last_error_path; }
int fmrb_app_get_last_error_line(void) { return s_last_error_line; }
const char* fmrb_app_get_last_error_msg(void) { return s_last_error_msg; }


void set_last_error_place(const char *path, size_t path_len, int line)
{
    s_last_error_path[0] = '\0';
    s_last_error_line = 0;
    // A path that does not fit is no place: a cut one names another file.
    if (!path || path[0] != '/' || path_len >= sizeof(s_last_error_path) || line <= 0) {
        return;
    }
    memcpy(s_last_error_path, path, path_len);
    s_last_error_path[path_len] = '\0';
    s_last_error_line = line;
}

// One line of a backtrace, "/dir/file.rb:12:in name": the length of the path
// and the line number, or 0 when it does not name a Ruby file by its path.
static size_t backtrace_place(const char *s, int *line)
{
    if (s[0] != '/') return 0;
    const char *p = strstr(s, ".rb:");
    if (!p || p[4] < '0' || p[4] > '9') return 0;
    *line = atoi(p + 4);
    return (size_t)(p + 3 - s);
}

// The place to show for a backtrace: the first line in the app's own folder,
// which is where the app went wrong when a library raised, else the first
// line that names a file.
static void set_place_from_backtrace(const fmrb_app_task_context_t *ctx, mrb_state *mrb, mrb_value bt)
{
    const char *slash = strrchr(ctx->filepath, '/');
    size_t dir_len = slash ? (size_t)(slash - ctx->filepath) + 1 : 0;
    for (mrb_int i = 0; i < RARRAY_LEN(bt); i++) {
        mrb_value v = mrb_ary_ref(mrb, bt, i);
        if (!mrb_string_p(v)) continue;
        const char *s = RSTRING_PTR(v);
        int line = 0;
        size_t len = backtrace_place(s, &line);
        if (len == 0) continue;
        bool own = dir_len > 0 && strncmp(s, ctx->filepath, dir_len) == 0;
        if (own || s_last_error_line == 0) {
            set_last_error_place(s, len, line);
        }
        if (own) return;
    }
}

// Store error with backtrace into static buffer
void set_last_error(fmrb_app_task_context_t *ctx, const char *plain_msg, mrb_state *mrb)
{
    strncpy(s_last_error_name, ctx->app_name, sizeof(s_last_error_name) - 1);
    s_last_error_name[sizeof(s_last_error_name) - 1] = '\0';
    s_last_error_path[0] = '\0';
    s_last_error_line = 0;

    size_t pos = 0;
    pos += fmrb_snprintf(s_last_error_msg + pos, FMRB_ERROR_BUF_SIZE - pos, "%s", plain_msg);

    // Append backtrace if exception is available
    if (mrb && mrb->exc) {
        mrb_value bt = mrb_exc_backtrace(mrb, mrb_obj_value(mrb->exc));
        if (mrb_array_p(bt)) {
            set_place_from_backtrace(ctx, mrb, bt);
            mrb_int bt_len = RARRAY_LEN(bt);
            for (mrb_int i = 0; i < bt_len && pos < FMRB_ERROR_BUF_SIZE - 2; i++) {
                mrb_value line = mrb_ary_ref(mrb, bt, i);
                if (mrb_string_p(line)) {
                    pos += fmrb_snprintf(s_last_error_msg + pos, FMRB_ERROR_BUF_SIZE - pos,
                                   "\n%s", RSTRING_PTR(line));
                }
            }
        }
    }
}

// Send lightweight error notification to kernel
// Full error details are in static buffer, kernel reads via fmrb_app_get_last_error_*
void notify_error_to_kernel(fmrb_app_task_context_t *ctx)
{
    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = ctx->app_id,
    };

    uint8_t *data = msg.data;
    size_t pos = 0;

    // Map with 2 entries: {"cmd": "app_error", "name": app_name}
    data[pos++] = 0x82;

    // "cmd" => "app_error"
    data[pos++] = 0xA3;
    memcpy(&data[pos], "cmd", 3); pos += 3;
    data[pos++] = 0xA9;
    memcpy(&data[pos], "app_error", 9); pos += 9;

    // "name" => app_name
    size_t name_len = strlen(ctx->app_name);
    if (name_len > 31) name_len = 31;
    data[pos++] = 0xA4;
    memcpy(&data[pos], "name", 4); pos += 4;
    data[pos++] = 0xA0 | (uint8_t)name_len;
    memcpy(&data[pos], ctx->app_name, name_len); pos += name_len;

    msg.size = pos;

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send error notification to kernel: %d", ret);
    }
}

// Tell the kernel the app is up. Sent from fmrb_app_canvas_create_main, the
// one point every runtime reaches only after its script is loaded and
// compiled, so the kernel can take down the "starting" indicator (and hand a
// fullscreen app the screen) at the moment there is something to show.
void fmrb_app_notify_started(fmrb_app_task_context_t *ctx)
{
    if (!ctx || ctx->started_notified) {
        return;
    }
    ctx->started_notified = true;

    fmrb_msg_t msg = {
        .type = FMRB_MSG_TYPE_APP_CONTROL,
        .src_pid = ctx->app_id,
    };

    uint8_t *data = msg.data;
    size_t pos = 0;

    // Map with 2 entries: {"cmd": "app_started", "pid": app_id}
    data[pos++] = 0x82;

    data[pos++] = 0xA3;
    memcpy(&data[pos], "cmd", 3); pos += 3;
    data[pos++] = 0xAB;
    memcpy(&data[pos], "app_started", 11); pos += 11;

    data[pos++] = 0xA3;
    memcpy(&data[pos], "pid", 3); pos += 3;
    // app_id is a slot index, well inside the 0-127 positive fixint range.
    data[pos++] = (uint8_t)(ctx->app_id & 0x7F);

    msg.size = pos;

    fmrb_err_t ret = fmrb_msg_send(PROC_ID_KERNEL, &msg, 100);
    if (ret != FMRB_OK) {
        FMRB_LOGW(TAG, "Failed to send started notification to kernel: %d", ret);
    }
}


/**
 * How the program's Task ended, told the way every mruby app's end is told:
 * an uncaught exception goes to the log, the error dialog and the kernel.
 */
bool report_mruby_result(fmrb_app_task_context_t* ctx, mrb_value task)
{
    // The scheduler files a task's uncaught exception away in the task's
    // result and clears mrb->exc (mruby-task task.c), so checking mrb->exc
    // alone reported "No exception detected" for a script that died on its
    // first line -- the app just vanished. Pull the filed exception back out
    // so it goes through the same reporting as any other.
    if (!ctx->mrb->exc && !mrb_nil_p(task)) {
        mrb_value task_result = mrb_task_value(ctx->mrb, task);
        if (mrb_obj_is_kind_of(ctx->mrb, task_result,
                               ctx->mrb->eException_class)) {
            ctx->mrb->exc = mrb_obj_ptr(task_result);
        }
    }

    if (ctx->mrb->exc) {
        if (ctx->mrb->exc == (struct RObject *)ctx->mrb->nomem_err) {
            log_pool_usage(ctx, "at NoMemoryError", true);
        }
        mrb_value exc_str = mrb_exc_get_output(ctx->mrb, (struct RObject *)ctx->mrb->exc);
        set_last_error(ctx, RSTRING_PTR(exc_str), ctx->mrb);
        FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);
        notify_error_to_kernel(ctx);
        mrb_print_error(ctx->mrb);
        return true;
    }
    FMRB_LOGI(TAG, "[%s] No exception detected", ctx->app_name);
    return false;
}

/*
 * A text held by the VM already (a String or a Symbol), without making one.
 * A Symbol's name may sit in mrb->symbuf, which the next symbol overwrites:
 * the caller copies it before reading another.
 */
static const char *held_text(mrb_state *mrb, mrb_value v, mrb_int *len)
{
    if (mrb_string_p(v)) {
        *len = RSTRING_LEN(v);
        return RSTRING_PTR(v);
    }
    if (mrb_symbol_p(v)) {
        return mrb_sym_name_len(mrb, mrb_symbol(v), len);
    }
    *len = 0;
    return NULL;
}

/*
 * The name of an exception's class, copied into buf, without making a
 * string: mrb_class_name builds one, and this runs when memory may have run
 * out. A named class keeps its name in __classname__ (a Symbol for a
 * top-level class, a String for a nested one); an anonymous class is shown
 * by the nearest named ancestor.
 */
static void exc_class_name(mrb_state *mrb, struct RObject *exc, char *buf, size_t size)
{
    for (struct RClass *c = mrb_class_real(exc->c); c; c = mrb_class_real(c->super)) {
        mrb_int len = 0;
        const char *name = held_text(mrb, mrb_obj_iv_get(mrb, (struct RObject *)c,
                                                         MRB_SYM(__classname__)), &len);
        if (name && len > 0) {
            fmrb_snprintf(buf, size, "%.*s", (int)len, name);
            return;
        }
    }
    fmrb_snprintf(buf, size, "Exception");
}

/*
 * mruby-task's hook (lib/upstream/patch/mruby/mruby-task.patch): a Task the
 * program made (Task.new) ended by an exception it did not handle. The
 * scheduler only files the exception away as the Task's result, so without
 * this the app said nothing and stopped answering whatever that Task served
 * (doc/archive/launcher_curation/report/sh3.md, 6). Told the way the program's own
 * exception is (report_mruby_result): the log, set_last_error and the
 * kernel, which shows its error dialog. The app goes on; whether to make the
 * Task again is the app's to decide.
 *
 * Called from the scheduler, between two slices, when memory may have run
 * out (NoMemoryError): nothing here makes a VM object. The texts are the
 * ones the exception and the Task hold already, and no backtrace is read
 * (mrb_exc_backtrace builds an array).
 */
void mrb_task_ended_by_exception(mrb_state *mrb, const mrb_task *t, mrb_value exc)
{
    fmrb_app_task_context_t *ctx = fmrb_current();
    if (!ctx || ctx->vm_type != FMRB_VM_TYPE_MRUBY || ctx->mrb != mrb) {
        return;
    }
    // The program's own Task: report_mruby_result tells it, with the
    // backtrace, once mrb_task_run returns.
    if (!mrb_nil_p(t->self) && mrb_obj_ptr(t->self) == ctx->mruby_program_task) {
        return;
    }

    struct RObject *eobj = mrb_obj_ptr(exc);
    char cls[48];
    exc_class_name(mrb, eobj, cls, sizeof(cls));

    char tname[32] = "";
    mrb_int len = 0;
    const char *p = held_text(mrb, t->name, &len);
    if (p && len > 0) {
        fmrb_snprintf(tname, sizeof(tname), " %.*s", (int)len, p);
    }

    struct RException *e = mrb_exc_ptr(exc);
    mrb_value mesg = e->mesg ? mrb_obj_value(e->mesg) : mrb_nil_value();
    p = mrb_string_p(mesg) ? held_text(mrb, mesg, &len) : NULL;
    if (!p) {
        p = cls;
        len = (mrb_int)strlen(cls);
    }

    bool nomem = mrb->nomem_err &&
                 mrb_obj_is_kind_of(mrb, exc, mrb_class_real(mrb->nomem_err->c));
    if (nomem) {
        log_pool_usage(ctx, "at NoMemoryError", true);
    }

    strncpy(s_last_error_name, ctx->app_name, sizeof(s_last_error_name) - 1);
    s_last_error_name[sizeof(s_last_error_name) - 1] = '\0';
    s_last_error_path[0] = '\0';  // no backtrace is read here, so no place
    s_last_error_line = 0;
    fmrb_snprintf(s_last_error_msg, FMRB_ERROR_BUF_SIZE, "Task%s ended: %s: %.*s",
                  tname, cls, (int)len, p);
    FMRB_LOGE(TAG, "[%s] %s", ctx->app_name, s_last_error_msg);

    // An app on its way out (asked to stop) gets no dialog: a Task that
    // falls over while its window is being taken down is in the log above.
    if (!ctx->expected_stop) {
        notify_error_to_kernel(ctx);
    }
}

