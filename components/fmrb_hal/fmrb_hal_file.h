#pragma once

#include <stdint.h>
#include <stdbool.h>
#include <stddef.h>
#include "fmrb_err.h"

#ifdef __cplusplus
extern "C" {
#endif

// File handle type (opaque)
typedef void* fmrb_file_t;

// Standard stream handles (special values for stdin/stdout/stderr)
// These are cast from small integers to avoid conflicts with real file handles
#define FMRB_STDIN_HANDLE  ((fmrb_file_t)(uintptr_t)0x10000001)
#define FMRB_STDOUT_HANDLE ((fmrb_file_t)(uintptr_t)0x10000002)
#define FMRB_STDERR_HANDLE ((fmrb_file_t)(uintptr_t)0x10000003)

// Directory handle type (opaque)
typedef void* fmrb_dir_t;

// File seek modes
typedef enum {
    FMRB_SEEK_SET = 0,  // Seek from beginning
    FMRB_SEEK_CUR = 1,  // Seek from current position
    FMRB_SEEK_END = 2   // Seek from end
} fmrb_seek_mode_t;

// File open flags
typedef enum {
    FMRB_O_RDONLY = 0x0001,  // Read only
    FMRB_O_WRONLY = 0x0002,  // Write only
    FMRB_O_RDWR   = 0x0004,  // Read and write
    FMRB_O_CREAT  = 0x0008,  // Create if not exists
    FMRB_O_TRUNC  = 0x0010,  // Truncate to zero length
    FMRB_O_APPEND = 0x0020   // Append mode
} fmrb_open_flags_t;

// File mode bits (POSIX-compatible)
#define FMRB_S_IFMT   0170000  // File type mask
#define FMRB_S_IFREG  0100000  // Regular file
#define FMRB_S_IFDIR  0040000  // Directory
#define FMRB_S_IFLNK  0120000  // Symbolic link

// File type checking macros
#define FMRB_S_ISREG(m)  (((m) & FMRB_S_IFMT) == FMRB_S_IFREG)
#define FMRB_S_ISDIR(m)  (((m) & FMRB_S_IFMT) == FMRB_S_IFDIR)
#define FMRB_S_ISLNK(m)  (((m) & FMRB_S_IFMT) == FMRB_S_IFLNK)

// Permission bits (for future use)
#define FMRB_S_IRWXU  0000700  // Owner: RWX
#define FMRB_S_IRUSR  0000400  // Owner: read
#define FMRB_S_IWUSR  0000200  // Owner: write
#define FMRB_S_IXUSR  0000100  // Owner: execute

// File info structure
typedef struct {
    char name[256];      // File/directory name
    uint32_t mode;       // File mode (POSIX-compatible: type + permissions)
    uint64_t size;       // File size in bytes
    bool is_dir;         // True if directory (deprecated, use FMRB_S_ISDIR(mode))
    uint32_t mtime;      // Modification time (Unix timestamp)
} fmrb_file_info_t;

/**
 * @brief Resolve a virtual path to the path the underlying VFS uses.
 *
 * Implements the single source of truth for path aliasing. On ESP32 the
 * implementation owns an alias table (e.g. "/" and "/flash" -> LittleFS
 * mount, "/sd" and "/mnt/sd" -> SD mount). On POSIX (Linux dev mode) it
 * roots everything under the local "flash" directory. Callers (file and
 * directory HALs alike) should run user-facing paths through this before
 * touching libc. A relative path is first put under the calling app's working
 * directory (fmrb_hal_file_chdir) and folded; an absolute one is resolved as
 * it is.
 *
 * @param virtual_path Path as seen by user code (must not be NULL).
 * @param out          Output buffer (must not be NULL).
 * @param out_len      Size of the output buffer.
 * @return FMRB_OK on success, FMRB_ERR_INVALID_PARAM if the buffer is too
 *         small or arguments are NULL.
 */
fmrb_err_t fmrb_hal_file_resolve_path(const char *virtual_path,
                                      char *out, size_t out_len);

/**
 * @brief Whether a virtual path lies in a read-only part of the namespace.
 *
 * True only where the platform keeps a tree it must not change: the native
 * Linux build's distribution tree (/usr, /lib, /app, ...; doc/linux_native/).
 * Writes, deletes and renames there fail with FMRB_ERR_READ_ONLY rather than
 * landing somewhere else. Always false on the devices, the simulation and the
 * browser, whose storage is one writable volume. Callers that bypass the file
 * HAL with libc (the directory HAL, the local file receiver) ask this first.
 *
 * @param virtual_path Path as seen by user code (must not be NULL).
 * @return true when the path must not be written.
 */
bool fmrb_hal_file_path_is_read_only(const char *virtual_path);

/**
 * @brief Whether the entry at a virtual path may not be removed or renamed.
 *
 * The question a delete asks before it is made: the same places as
 * fmrb_hal_file_path_is_read_only (the native build's distribution tree and
 * /mnt/root), but judged on the entry rather than on what it points at, so a
 * symbolic link in the home that points out of it may still be removed.
 * Always false on the devices, the simulation and the browser.
 *
 * @param virtual_path Path as seen by user code (must not be NULL).
 * @return true when removing or renaming the entry would be refused.
 */
bool fmrb_hal_file_entry_is_read_only(const char *virtual_path);

/**
 * @brief Make or remove one directory under a host place (POSIX HAL only).
 *
 * The directory HAL's Dir.mkdir / Dir.rmdir on the native Linux build. Under
 * /mnt/host the change is made by walking from the home one name at a time
 * (openat, O_NOFOLLOW), so a symbolic link swapped in after the read-only
 * check cannot carry it out of the home. Not implemented on ESP32; callers
 * guard the call with FMRB_PLATFORM_HOSTED.
 *
 * @param virtual_path Path as seen by user code.
 * @param remove       true: rmdir, false: mkdir with @p mode.
 * @param mode         Permission bits for mkdir.
 * @param out_ret      Set to 0 or -1 (errno set), like mkdir(2) / rmdir(2).
 * @return true when the path is under a host place and the call was made
 *         here; false when the caller should do it as before.
 */
bool fmrb_hal_file_host_dir_change(const char *virtual_path, bool remove, int mode, int *out_ret);

/**
 * @brief Look up the synthetic children of a virtual mount-point directory.
 *
 * Some directories ("/" containing the "mnt" mount-point parent, "/mnt"
 * containing "sd", etc.) only exist conceptually - no real entry sits on the
 * underlying VFS. The directory HAL uses this table to make Dir.open and
 * stat behave consistently for those paths so callers can navigate the full
 * Unix-style namespace without any special-case code.
 *
 * @param virtual_path Path to look up (must not be NULL).
 * @param out_count    Optional out param receiving the number of children.
 * @return Pointer to a static, contiguous array of `*out_count` C strings,
 *         or NULL if the path is not a known virtual directory.
 */
const char *const *fmrb_hal_file_virtual_children(const char *virtual_path,
                                                  size_t *out_count);

/**
 * @brief Initialize file system
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_init(void);

/**
 * @brief Deinitialize file system
 */
void fmrb_hal_file_deinit(void);

/**
 * @brief Mount the SD card now, on a board whose slot is powered later than
 *        fmrb_hal_file_init() (FMRB_SD_MOUNT_LATE in fmrb_pin_assign.h: the
 *        CoreP4X's slot is fed through an IO expander the display brings up).
 *        ESP32 only. A missing card is not an error worth more than a line.
 * @return FMRB_OK when a card is mounted (or already was)
 */
fmrb_err_t fmrb_hal_file_mount_sd_late(void);

/**
 * @brief Open a file
 * @param path File path
 * @param flags Open flags (can be OR'd together)
 * @param out_handle Output file handle
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_open(const char *path, uint32_t flags, fmrb_file_t *out_handle);

/**
 * @brief Close a file
 * @param handle File handle
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_close(fmrb_file_t handle);

/**
 * @brief Read from file
 * @param handle File handle
 * @param buffer Buffer to read into
 * @param size Number of bytes to read
 * @param bytes_read Number of bytes actually read
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_read(fmrb_file_t handle, void *buffer, size_t size, size_t *bytes_read);

/**
 * @brief Write to file
 * @param handle File handle
 * @param buffer Buffer to write from
 * @param size Number of bytes to write
 * @param bytes_written Number of bytes actually written
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_write(fmrb_file_t handle, const void *buffer, size_t size, size_t *bytes_written);

/**
 * @brief Seek to position in file
 * @param handle File handle
 * @param offset Offset to seek
 * @param mode Seek mode
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_seek(fmrb_file_t handle, int32_t offset, fmrb_seek_mode_t mode);

/**
 * @brief Get current position in file
 * @param handle File handle
 * @param position Output position
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_tell(fmrb_file_t handle, uint32_t *position);

/**
 * @brief Delete a file
 * @param path File path
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_remove(const char *path);

/**
 * @brief Rename/move a file
 * @param old_path Old file path
 * @param new_path New file path
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_rename(const char *old_path, const char *new_path);

/**
 * @brief Get file information
 * @param path File path
 * @param info Output file info
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_stat(const char *path, fmrb_file_info_t *info);

/**
 * @brief Create a directory
 * @param path Directory path
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_mkdir(const char *path);

/**
 * @brief Remove a directory (must be empty)
 * @param path Directory path
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_rmdir(const char *path);

/**
 * @brief Open a directory for reading
 * @param path Directory path
 * @param out_handle Output directory handle
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_opendir(const char *path, fmrb_dir_t *out_handle);

/**
 * @brief Close a directory
 * @param handle Directory handle
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_closedir(fmrb_dir_t handle);

/**
 * @brief Read next entry from directory
 * @param handle Directory handle
 * @param info Output file info
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if no more entries
 */
fmrb_err_t fmrb_hal_file_readdir(fmrb_dir_t handle, fmrb_file_info_t *info);

/**
 * @brief Read the next entry's name only, without stat()ing it
 *
 * fmrb_hal_file_readdir() fills size/mtime/mode with a stat() per entry,
 * which costs milliseconds per entry on LittleFS. A caller that only needs
 * the names (Ruby's Dir#read) uses this instead.
 * @param handle Directory handle
 * @param name Output buffer for the entry name (NUL-terminated, truncated to fit)
 * @param cap Size of name in bytes (at least 1)
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if no more entries
 */
fmrb_err_t fmrb_hal_file_readdir_name(fmrb_dir_t handle, char *name, size_t cap);

/**
 * @brief Flush file buffers to storage
 * @param handle File handle
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_sync(fmrb_file_t handle);

/**
 * @brief Get file size
 * @param handle File handle
 * @param size Output file size in bytes
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_size(fmrb_file_t handle, uint32_t *size);

/*
 * The working directory (doc/api_fixes F7).
 *
 * Each app has its own, kept here rather than in the process (the process's
 * chdir() would move every app's paths at once, and ESP-IDF has none). It
 * starts at "/", is seen only by the app that set it, and is gone when the app
 * ends. A task that is not an app (the kernel, the host and the C tasks) is
 * always at "/". Relative paths given to any fmrb_hal_file_* call (and to
 * fmrb_hal_file_resolve_path) are taken from it; absolute paths are not
 * touched.
 */

/** Longest working directory, with its NUL (the device's path bound). */
#define FMRB_HAL_FILE_CWD_MAX 128

/**
 * @brief Which app the calling task is, for the working directory.
 * @return 0..FMRB_MAX_APPS-1, or -1 when the caller is not an app.
 */
typedef int (*fmrb_hal_file_cwd_slot_fn_t)(void);

/**
 * @brief Install the function that names the calling app (the app layer, at
 *        boot). Without one every task is at "/" and chdir fails.
 */
void fmrb_hal_file_set_cwd_slot(fmrb_hal_file_cwd_slot_fn_t fn);

/**
 * @brief Put an app's working directory back to "/" (the app layer, when the
 *        app in that slot ends).
 * @param slot The app's slot (as the slot function returns it).
 */
void fmrb_hal_file_cwd_forget(int slot);

/**
 * @brief Change the calling app's working directory
 *
 * A relative path is taken from the current one; "." and ".." are folded and
 * never climb above "/". The directory has to be there (fmrb_hal_file_stat).
 * The process's working directory is never changed.
 *
 * @param path Directory path
 * @return FMRB_OK; FMRB_ERR_NOT_FOUND when nothing is there,
 *         FMRB_ERR_INVALID_STATE when it is not a directory,
 *         FMRB_ERR_INVALID_PARAM when the result is longer than
 *         FMRB_HAL_FILE_CWD_MAX - 1, FMRB_ERR_NOT_SUPPORTED when the caller
 *         is not an app.
 */
fmrb_err_t fmrb_hal_file_chdir(const char *path);

/**
 * @brief Get the calling app's working directory ("/" for a non-app task)
 * @param buffer Buffer to store path
 * @param size Buffer size
 * @return FMRB_OK, or FMRB_ERR_INVALID_PARAM when it does not fit
 */
fmrb_err_t fmrb_hal_file_getcwd(char *buffer, size_t size);

/**
 * @brief Change file modification time
 * @param path File path
 * @param mtime Modification time (Unix timestamp)
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_utime(const char *path, uint32_t mtime);

/**
 * @brief Change file attributes/permissions
 * @param path File path
 * @param attr Attributes (platform-specific)
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_chmod(const char *path, uint32_t attr);

/**
 * @brief Get filesystem statistics
 * @param path Path to mounted filesystem
 * @param total_bytes Total bytes on filesystem (can be NULL)
 * @param free_bytes Free bytes on filesystem (can be NULL)
 * @return FMRB_OK on success, error code otherwise
 */
fmrb_err_t fmrb_hal_file_statfs(const char *path, uint64_t *total_bytes, uint64_t *free_bytes);

/**
 * @brief Format filesystem
 * @param path Path to device/partition
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_mkfs(const char *path);

/**
 * @brief Get volume label
 * @param path Path to filesystem
 * @param label Buffer to store label (must be at least 12 bytes)
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_getlabel(const char *path, char *label);

/**
 * @brief Set volume label
 * @param path Path to filesystem
 * @param label New label (max 11 chars)
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_setlabel(const char *path, const char *label);

/**
 * @brief Get sector size
 * @return Sector size in bytes, or 0 if not supported
 */
uint32_t fmrb_hal_file_sector_size(void);

/**
 * @brief Get physical address of file data (for XIP)
 * @param handle File handle
 * @param addr Output physical address
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_physical_address(fmrb_file_t handle, uintptr_t *addr);

/**
 * @brief Erase storage volume
 * @param volume Volume name (e.g., "0:")
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_erase(const char *volume);

/**
 * @brief Check if file is stored contiguously
 * @param path File path
 * @param is_contiguous Output: true if contiguous
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if not available
 */
fmrb_err_t fmrb_hal_file_is_contiguous(const char *path, bool *is_contiguous);

/**
 * @brief Mount filesystem (if manual mount is required)
 * @param path Mount point path
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if auto-mounted
 */
fmrb_err_t fmrb_hal_file_mount(const char *path);

/**
 * @brief Unmount filesystem (if manual unmount is required)
 * @param path Mount point path
 * @return FMRB_OK on success, FMRB_ERR_NOT_SUPPORTED if auto-mounted
 */
fmrb_err_t fmrb_hal_file_unmount(const char *path);

/**
 * @brief Take the lock that serializes every file HAL operation
 *
 * Every fmrb_hal_file_* call that reaches the filesystem runs inside this
 * lock, and so does every lock the filesystem takes underneath it (the
 * LittleFS mutex, the newlib FILE lock). Holding it therefore proves that no
 * other task is inside a file operation.
 *
 * Two users: code that calls the VFS directly on behalf of an app (the Ruby
 * Dir class), so that it is covered by the same guarantee, and the forced
 * app kill, which holds it across the task delete so that the app cannot be
 * deleted halfway through a file operation. A task deleted there would keep
 * the filesystem's own mutex for good and every later file access, from any
 * task, would wait forever.
 *
 * Not recursive: do not call fmrb_hal_file_* while holding it.
 *
 * @param timeout_ms How long to wait; UINT32_MAX waits forever
 * @return true if the lock was taken
 */
bool fmrb_hal_file_lock(uint32_t timeout_ms);

/**
 * @brief Release the lock taken by fmrb_hal_file_lock()
 */
void fmrb_hal_file_unlock(void);

/**
 * @brief Close every file and directory handle opened by a task
 *
 * For the end of an app: whatever the app left open (a forced kill in the
 * middle of a write, an unwind that skipped its close) would otherwise hold a
 * handle slot, a VFS descriptor and the filesystem's open-file state for
 * good. Closing commits what was written so far, so a file that was being
 * written ends up holding the bytes written before the app ended.
 *
 * The caller must hold fmrb_hal_file_lock(). Holding it is also what makes
 * the owner key safe after a delete: no task can open a file (and so reuse a
 * freed task handle as an owner) while the lock is held.
 *
 * @param owner Task handle of the opener
 * @return Number of handles closed
 */
size_t fmrb_hal_file_close_owned_locked(void *owner);

/** What is happening to a file a change hook is told about. */
typedef enum {
    FMRB_FILE_CHANGE_BEGIN = 0,  /**< about to be written, removed or replaced */
    FMRB_FILE_CHANGE_WRITTEN,    /**< done: the file is there (closed after a write, renamed in) */
    FMRB_FILE_CHANGE_REMOVED,    /**< done: the file is gone (removed, renamed away) */
} fmrb_file_change_t;

/**
 * @brief Called around a change to a file.
 *
 * The one user is the kanji dictionary's task, which keeps its file open and
 * must let go of it before the file can be removed or replaced (LittleFS
 * refuses to remove an open file). BEGIN may wait a little for that (never
 * under the file lock); WRITTEN and REMOVED never wait and may come with the
 * file lock held.
 *
 * @param real_path The path as fmrb_hal_file_resolve_path gives it. NULL
 *                  for the end of a write reported by a close (the HAL does
 *                  not keep names): the path the hook answered true for.
 * @param change    What is happening.
 * @return true when the hook cares about this path (the HAL then reports the
 *         end of the change too).
 */
typedef bool (*fmrb_hal_file_change_hook_t)(const char *real_path, fmrb_file_change_t change);

/**
 * @brief Install the change hook (one; NULL removes it).
 *
 * The file HAL calls it from fmrb_hal_file_open with a write flag (BEGIN
 * before the open, WRITTEN at the close), fmrb_hal_file_remove and
 * fmrb_hal_file_rename (both names). Code that writes with libc directly
 * (the dev remote's /fs/put and /fs/del) calls fmrb_hal_file_change itself.
 */
void fmrb_hal_file_set_change_hook(fmrb_hal_file_change_hook_t hook);

/**
 * @brief Tell the change hook about a change (no-op without a hook).
 * @param real_path The path as fmrb_hal_file_resolve_path gives it.
 * @return The hook's answer; false without a hook.
 */
bool fmrb_hal_file_change(const char *real_path, fmrb_file_change_t change);

#ifdef __cplusplus
}
#endif
