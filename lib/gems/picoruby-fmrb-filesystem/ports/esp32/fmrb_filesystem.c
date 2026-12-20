/*
 * FMRuby Filesystem - File class C extensions
 *
 * Provides File test methods and I/O using fmrb_hal_file API
 * File class inherits from IO class for CRuby compatibility
 */

#include <mruby.h>
#include <mruby/presym.h>
#include <mruby/class.h>
#include <mruby/string.h>
#include <mruby/data.h>
#include <mruby/variable.h>
#include <stdint.h>
#include "fmrb_hal_file.h"
#include "../../include/picoruby_fmrb_filesystem.h"

// File shares IO's data struct layout, attached via mrb_data_init from
// IO._new. File-specific methods access it through DATA_PTR using this local
// alias for readability.
typedef struct {
  fmrb_file_t handle;  // File handle from HAL
  int flags;           // FMRB_O_* open flags
  int closed;          // Closed flag
} mrb_file_data_t;

/*
 * call-seq:
 *   File.file?(path) -> true or false
 *
 * Returns true if the named file exists and is a regular file.
 */
static mrb_value
mrb_file_s_file_p(mrb_state *mrb, mrb_value self)
{
  char *path;
  mrb_get_args(mrb, "z", &path);

  fmrb_file_info_t info;
  if (fmrb_hal_file_stat(path, &info) != FMRB_OK) {
    return mrb_false_value();
  }

  return mrb_bool_value(FMRB_S_ISREG(info.mode));
}

/*
 * File._getwd -> String: the app's working directory (fmrb_hal_file_getcwd),
 * the base File.expand_path puts a relative path on. Here rather than
 * Dir.getwd so that File does not depend on mruby-dir.
 */
static mrb_value
mrb_file_s_getwd(mrb_state *mrb, mrb_value self)
{
  (void)self;
  char cwd[FMRB_HAL_FILE_CWD_MAX];
  if (fmrb_hal_file_getcwd(cwd, sizeof(cwd)) != FMRB_OK) {
    return mrb_str_new_lit(mrb, "/");
  }
  return mrb_str_new_cstr(mrb, cwd);
}

/*
 * call-seq:
 *   File.exist?(path) -> true or false
 *   File.exists?(path) -> true or false
 *
 * Returns true if the named file exists.
 */
static mrb_value
mrb_file_s_exist_p(mrb_state *mrb, mrb_value self)
{
  char *path;
  mrb_get_args(mrb, "z", &path);

  fmrb_file_info_t info;
  return mrb_bool_value(fmrb_hal_file_stat(path, &info) == FMRB_OK);
}

/*
 * call-seq:
 *   File.directory?(path) -> true or false
 *
 * Returns true if the named file is a directory.
 */
static mrb_value
mrb_file_s_directory_p(mrb_state *mrb, mrb_value self)
{
  char *path;
  mrb_get_args(mrb, "z", &path);

  fmrb_file_info_t info;
  if (fmrb_hal_file_stat(path, &info) != FMRB_OK) {
    return mrb_false_value();
  }

  return mrb_bool_value(FMRB_S_ISDIR(info.mode));
}

/*
 * call-seq:
 *   File.size(path) -> integer
 *
 * Returns the size of the file in bytes.
 */
static mrb_value
mrb_file_s_size(mrb_state *mrb, mrb_value self)
{
  char *path;
  mrb_get_args(mrb, "z", &path);

  fmrb_file_info_t info;
  if (fmrb_hal_file_stat(path, &info) != FMRB_OK) {
    mrb_raisef(mrb, E_RUNTIME_ERROR, "stat failed for %s", path);
  }

  return mrb_int_value(mrb, (mrb_int)info.size);
}

/*
 * call-seq:
 *   File.mtime(path) -> time
 *
 * The time the file was last changed, as a Time (CRuby's File.mtime).
 */
static mrb_value
mrb_file_s_mtime(mrb_state *mrb, mrb_value self)
{
  char *path;
  mrb_get_args(mrb, "z", &path);

  fmrb_file_info_t info;
  if (fmrb_hal_file_stat(path, &info) != FMRB_OK) {
    mrb_raisef(mrb, E_RUNTIME_ERROR, "stat failed for %s", path);
  }
  struct RClass *time_class = mrb_class_get_id(mrb, MRB_SYM(Time));
  return mrb_funcall_id(mrb, mrb_obj_value(time_class), MRB_SYM(at), 1, mrb_int_value(mrb, (mrb_int)info.mtime));
}

/*
 * call-seq:
 *   File.delete(path) -> 1
 *   File.unlink(path) -> 1
 *
 * Deletes the named file. Returns 1 on success.
 */
static mrb_value
mrb_file_s_unlink(mrb_state *mrb, mrb_value self)
{
  char *path;
  mrb_get_args(mrb, "z", &path);

  if (fmrb_hal_file_remove(path) != FMRB_OK) {
    mrb_raisef(mrb, E_RUNTIME_ERROR, "cannot delete %s", path);
  }

  return mrb_int_value(mrb, 1);
}

/*
 * call-seq:
 *   File.rename(old_path, new_path) -> 0
 *
 * Renames or moves a file. Returns 0 on success.
 */
static mrb_value
mrb_file_s_rename(mrb_state *mrb, mrb_value self)
{
  char *old_path, *new_path;
  mrb_get_args(mrb, "zz", &old_path, &new_path);

  if (fmrb_hal_file_rename(old_path, new_path) != FMRB_OK) {
    mrb_raisef(mrb, E_RUNTIME_ERROR, "cannot rename %s to %s", old_path, new_path);
  }

  return mrb_int_value(mrb, 0);
}

/*
 * call-seq:
 *   file.read(length = nil) -> string or nil
 *
 * Reads length bytes from file, or all remaining bytes if length is nil.
 * This overrides IO#read to provide file-specific behavior.
 */
static mrb_value
mrb_file_read(mrb_state *mrb, mrb_value self)
{
  mrb_file_data_t *file;
  mrb_int length = -1;
  mrb_value str;
  char *buf;
  size_t bytes_read;
  fmrb_err_t err;

  file = (mrb_file_data_t *)DATA_PTR(self);
  if (!file || file->closed) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "closed stream");
  }

  mrb_get_args(mrb, "|i", &length);

  // A file opened only for writing ("w", "a") raises, as IO#read does,
  // instead of reading "" (the flags are the FMRB_O_* IO._new stored).
  if (!(file->flags & (FMRB_O_RDONLY | FMRB_O_RDWR))) {
    mrb_raise(mrb, mrb_class_get(mrb, "IOError"), "not opened for reading");
  }

  // If length not specified, read entire file
  if (length < 0) {
    uint32_t size;
    err = fmrb_hal_file_size(file->handle, &size);
    if (err != FMRB_OK) {
      mrb_raise(mrb, E_RUNTIME_ERROR, "failed to get file size");
    }

    // Get current position
    uint32_t pos;
    err = fmrb_hal_file_tell(file->handle, &pos);
    if (err != FMRB_OK) {
      mrb_raise(mrb, E_RUNTIME_ERROR, "failed to get file position");
    }

    length = size - pos;
  }

  if (length == 0) {
    return mrb_str_new_cstr(mrb, "");
  }

  // Read straight into the string. A temporary buffer plus a copy asked the
  // app's pool for two blocks of the file's size at once, and a contiguous
  // block that size is what a pool left in pieces by a compile runs out of
  // first (require reads each file whole; doc/reference/app_memory.md).
  str = mrb_str_new_capa(mrb, (size_t)length);
  buf = RSTRING_PTR(str);

  err = fmrb_hal_file_read(file->handle, buf, length, &bytes_read);
  if (err != FMRB_OK) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "failed to read from file");
  }

  mrb_str_resize(mrb, str, (mrb_int)bytes_read);

  return str;
}

/*
 * call-seq:
 *   file._seek(offset, whence) -> 0
 *
 * Moves the read/write position (whence: 0 = from the start, 1 = from the
 * current position, 2 = from the end). File#seek in mrblib/file.rb calls this
 * after dropping what gets has buffered.
 */
static mrb_value
mrb_file__seek(mrb_state *mrb, mrb_value self)
{
  mrb_file_data_t *file;
  mrb_int offset;
  mrb_int whence;
  fmrb_seek_mode_t mode;

  file = (mrb_file_data_t *)DATA_PTR(self);
  if (!file || file->closed) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "closed stream");
  }
  mrb_get_args(mrb, "ii", &offset, &whence);

  switch (whence) {
    case 0: mode = FMRB_SEEK_SET; break;
    case 1: mode = FMRB_SEEK_CUR; break;
    case 2: mode = FMRB_SEEK_END; break;
    default:
      mrb_raisef(mrb, E_ARGUMENT_ERROR, "invalid whence: %i", whence);
      return mrb_nil_value();
  }
#if MRB_INT_BIT > 32
  if (offset < INT32_MIN || offset > INT32_MAX) {
    mrb_raise(mrb, E_ARGUMENT_ERROR, "offset out of range");
  }
#endif
  if (fmrb_hal_file_seek(file->handle, (int32_t)offset, mode) != FMRB_OK) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "failed to seek");
  }
  return mrb_fixnum_value(0);
}

/*
 * call-seq:
 *   file._tell -> Integer
 *
 * The position in the file, in bytes from the start (fmrb_hal_file_tell).
 */
static mrb_value
mrb_file__tell(mrb_state *mrb, mrb_value self)
{
  mrb_file_data_t *file;
  uint32_t pos;

  file = (mrb_file_data_t *)DATA_PTR(self);
  if (!file || file->closed) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "closed stream");
  }
  if (fmrb_hal_file_tell(file->handle, &pos) != FMRB_OK) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "failed to get file position");
  }
  return mrb_int_value(mrb, (mrb_int)pos);
}

// Note: write, close, and closed? methods are inherited from IO class
// No need to redefine them here

/*
 * Implementation functions
 */
void
mrb_picoruby_fmrb_filesystem_init_impl(mrb_state *mrb)
{
  struct RClass *file_class = NULL;
  struct RClass *io_class = NULL;

  // Get IO class (must be defined by picoruby-fmrb-io gem first)
  if (!mrb_class_defined_id(mrb, MRB_SYM(IO))) {
    mrb_raise(mrb, E_RUNTIME_ERROR, "IO class not found - picoruby-fmrb-io must be loaded first");
    return;
  }
  io_class = mrb_class_get_id(mrb, MRB_SYM(IO));

  // Define File class inheriting from IO
  // Ruby's mrblib/file.rb will reopen this class and add Ruby methods
  file_class = mrb_define_class(mrb, "File", io_class);

  // Set instance type to CDATA to allow C data attachment
  MRB_SET_INSTANCE_TT(file_class, MRB_TT_CDATA);

  // Class methods (File test methods)
  mrb_define_class_method(mrb, file_class, "file?", mrb_file_s_file_p, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "exist?", mrb_file_s_exist_p, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "exists?", mrb_file_s_exist_p, MRB_ARGS_REQ(1));  // Alias
  mrb_define_class_method(mrb, file_class, "directory?", mrb_file_s_directory_p, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "size", mrb_file_s_size, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "mtime", mrb_file_s_mtime, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "delete", mrb_file_s_unlink, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "unlink", mrb_file_s_unlink, MRB_ARGS_REQ(1));
  mrb_define_class_method(mrb, file_class, "rename", mrb_file_s_rename, MRB_ARGS_REQ(2));
  mrb_define_class_method(mrb, file_class, "_getwd", mrb_file_s_getwd, MRB_ARGS_NONE());

  // Instance methods (File-specific methods only)
  // _new/write/close/closed?/_flush are inherited from IO; File.new (Ruby)
  // opens via IO.sysopen and delegates to IO.new(fd, mode), so File instances
  // share the IO data layout and do not need a separate _open.
  mrb_define_method(mrb, file_class, "read", mrb_file_read, MRB_ARGS_OPT(1));  // Override IO#read
  mrb_define_method(mrb, file_class, "_seek", mrb_file__seek, MRB_ARGS_REQ(2));
  mrb_define_method(mrb, file_class, "_tell", mrb_file__tell, MRB_ARGS_NONE());

  // IO::SEEK_SET / SEEK_CUR / SEEK_END for File#seek (picoruby-fmrb-io has
  // no seek of its own, so the constants are set here).
  if (!mrb_const_defined(mrb, mrb_obj_value(io_class), mrb_intern_lit(mrb, "SEEK_SET"))) {
    mrb_define_const(mrb, io_class, "SEEK_SET", mrb_int_value(mrb, 0));
    mrb_define_const(mrb, io_class, "SEEK_CUR", mrb_int_value(mrb, 1));
    mrb_define_const(mrb, io_class, "SEEK_END", mrb_int_value(mrb, 2));
  }

  // Define File::Constants module
  struct RClass *constants_module = mrb_define_module_under(mrb, file_class, "Constants");

  // File open mode flags (POSIX-compatible values)
  mrb_define_const(mrb, constants_module, "RDONLY",    mrb_int_value(mrb, 0x0000));
  mrb_define_const(mrb, constants_module, "WRONLY",    mrb_int_value(mrb, 0x0001));
  mrb_define_const(mrb, constants_module, "RDWR",      mrb_int_value(mrb, 0x0002));
  mrb_define_const(mrb, constants_module, "APPEND",    mrb_int_value(mrb, 0x0008));
  mrb_define_const(mrb, constants_module, "CREAT",     mrb_int_value(mrb, 0x0040));
  mrb_define_const(mrb, constants_module, "EXCL",      mrb_int_value(mrb, 0x0100));
  mrb_define_const(mrb, constants_module, "TRUNC",     mrb_int_value(mrb, 0x0080));
  mrb_define_const(mrb, constants_module, "NONBLOCK",  mrb_int_value(mrb, 0x0004));
  mrb_define_const(mrb, constants_module, "NOCTTY",    mrb_int_value(mrb, 0x0200));
  mrb_define_const(mrb, constants_module, "BINARY",    mrb_int_value(mrb, 0x0800));
  mrb_define_const(mrb, constants_module, "SHARE_DELETE", mrb_int_value(mrb, 0x1000));
  mrb_define_const(mrb, constants_module, "SYNC",      mrb_int_value(mrb, 0x0010));
  mrb_define_const(mrb, constants_module, "DSYNC",     mrb_int_value(mrb, 0x00008000));
  mrb_define_const(mrb, constants_module, "RSYNC",     mrb_int_value(mrb, 0x00010000));
  mrb_define_const(mrb, constants_module, "NOFOLLOW",  mrb_int_value(mrb, 0x0020));
  mrb_define_const(mrb, constants_module, "NOATIME",   mrb_int_value(mrb, 0x4000));
  mrb_define_const(mrb, constants_module, "DIRECT",    mrb_int_value(mrb, 0x0400));
  mrb_define_const(mrb, constants_module, "TMPFILE",   mrb_int_value(mrb, 0x2000));

  // File lock flags
  mrb_define_const(mrb, constants_module, "LOCK_SH",   mrb_int_value(mrb, 1));
  mrb_define_const(mrb, constants_module, "LOCK_EX",   mrb_int_value(mrb, 2));
  mrb_define_const(mrb, constants_module, "LOCK_UN",   mrb_int_value(mrb, 8));
  mrb_define_const(mrb, constants_module, "LOCK_NB",   mrb_int_value(mrb, 4));

  // Path separator constants
  mrb_define_const(mrb, constants_module, "SEPARATOR", mrb_str_new_cstr(mrb, "/"));
  mrb_define_const(mrb, constants_module, "PATH_SEPARATOR", mrb_str_new_cstr(mrb, ":"));
  mrb_define_const(mrb, constants_module, "ALT_SEPARATOR", mrb_nil_value());
  mrb_define_const(mrb, constants_module, "NULL", mrb_str_new_cstr(mrb, "\0"));

  // Filename matching constants (FNM_*)
  mrb_define_const(mrb, constants_module, "FNM_SYSCASE",  mrb_int_value(mrb, 0));
  mrb_define_const(mrb, constants_module, "FNM_NOESCAPE", mrb_int_value(mrb, 1));
  mrb_define_const(mrb, constants_module, "FNM_PATHNAME", mrb_int_value(mrb, 2));
  mrb_define_const(mrb, constants_module, "FNM_DOTMATCH", mrb_int_value(mrb, 4));
  mrb_define_const(mrb, constants_module, "FNM_CASEFOLD", mrb_int_value(mrb, 8));
}

void
mrb_picoruby_fmrb_filesystem_final_impl(mrb_state *mrb)
{
  // Nothing to clean up
}
