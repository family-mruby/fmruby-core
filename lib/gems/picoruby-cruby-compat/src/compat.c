/*
 * picoruby-cruby-compat: the C half (Process.clock_gettime's clock, and the
 * errno numbers of this platform for the Errno classes).
 */
#include <time.h>
#include <errno.h>
#include <mruby.h>
#include <mruby/class.h>
#include <mruby/array.h>
#include <mruby/variable.h>

/* Process.__clock(id) -> Float seconds of the POSIX clock id */
static mrb_value
compat_clock(mrb_state *mrb, mrb_value self)
{
  mrb_int id;
  mrb_get_args(mrb, "i", &id);
  struct timespec ts;
  clockid_t c = CLOCK_REALTIME;
  if (id == 1) c = CLOCK_MONOTONIC;
#ifdef CLOCK_PROCESS_CPUTIME_ID
  else if (id == 2) c = CLOCK_PROCESS_CPUTIME_ID;
#endif
  if (clock_gettime(c, &ts) != 0) {
    mrb_raise(mrb, E_ARGUMENT_ERROR, "clock_gettime failed");
  }
  return mrb_float_value(mrb, (mrb_float)ts.tv_sec + (mrb_float)ts.tv_nsec / 1e9);
}

/* The errno names this platform's errno.h has, with their numbers: the
   Errno classes (mrblib/05_errno.rb) are made from it, so Errno::ENOENT::Errno
   is what the VM's C finds in errno here (Linux and Emscripten differ). */
struct compat_errno { const char *name; int no; };
#define ERRNO(n) { #n, n }
static const struct compat_errno compat_errnos[] = {
#ifdef EPERM
  ERRNO(EPERM),
#endif
#ifdef ENOENT
  ERRNO(ENOENT),
#endif
#ifdef ESRCH
  ERRNO(ESRCH),
#endif
#ifdef EINTR
  ERRNO(EINTR),
#endif
#ifdef EIO
  ERRNO(EIO),
#endif
#ifdef ENXIO
  ERRNO(ENXIO),
#endif
#ifdef E2BIG
  ERRNO(E2BIG),
#endif
#ifdef ENOEXEC
  ERRNO(ENOEXEC),
#endif
#ifdef EBADF
  ERRNO(EBADF),
#endif
#ifdef ECHILD
  ERRNO(ECHILD),
#endif
#ifdef EAGAIN
  ERRNO(EAGAIN),
#endif
#ifdef ENOMEM
  ERRNO(ENOMEM),
#endif
#ifdef EACCES
  ERRNO(EACCES),
#endif
#ifdef EFAULT
  ERRNO(EFAULT),
#endif
#ifdef EBUSY
  ERRNO(EBUSY),
#endif
#ifdef EEXIST
  ERRNO(EEXIST),
#endif
#ifdef EXDEV
  ERRNO(EXDEV),
#endif
#ifdef ENODEV
  ERRNO(ENODEV),
#endif
#ifdef ENOTDIR
  ERRNO(ENOTDIR),
#endif
#ifdef EISDIR
  ERRNO(EISDIR),
#endif
#ifdef EINVAL
  ERRNO(EINVAL),
#endif
#ifdef ENFILE
  ERRNO(ENFILE),
#endif
#ifdef EMFILE
  ERRNO(EMFILE),
#endif
#ifdef ENOTTY
  ERRNO(ENOTTY),
#endif
#ifdef ETXTBSY
  ERRNO(ETXTBSY),
#endif
#ifdef EFBIG
  ERRNO(EFBIG),
#endif
#ifdef ENOSPC
  ERRNO(ENOSPC),
#endif
#ifdef ESPIPE
  ERRNO(ESPIPE),
#endif
#ifdef EROFS
  ERRNO(EROFS),
#endif
#ifdef EMLINK
  ERRNO(EMLINK),
#endif
#ifdef EPIPE
  ERRNO(EPIPE),
#endif
#ifdef EDOM
  ERRNO(EDOM),
#endif
#ifdef ERANGE
  ERRNO(ERANGE),
#endif
#ifdef EDEADLK
  ERRNO(EDEADLK),
#endif
#ifdef ENAMETOOLONG
  ERRNO(ENAMETOOLONG),
#endif
#ifdef ENOLCK
  ERRNO(ENOLCK),
#endif
#ifdef ENOSYS
  ERRNO(ENOSYS),
#endif
#ifdef ENOTEMPTY
  ERRNO(ENOTEMPTY),
#endif
#ifdef ELOOP
  ERRNO(ELOOP),
#endif
#ifdef EWOULDBLOCK
  ERRNO(EWOULDBLOCK),
#endif
#ifdef ENOTSUP
  ERRNO(ENOTSUP),
#endif
#ifdef EOPNOTSUPP
  ERRNO(EOPNOTSUPP),
#endif
#ifdef EOVERFLOW
  ERRNO(EOVERFLOW),
#endif
#ifdef EILSEQ
  ERRNO(EILSEQ),
#endif
#ifdef ENOTSOCK
  ERRNO(ENOTSOCK),
#endif
#ifdef EDESTADDRREQ
  ERRNO(EDESTADDRREQ),
#endif
#ifdef EMSGSIZE
  ERRNO(EMSGSIZE),
#endif
#ifdef EPROTOTYPE
  ERRNO(EPROTOTYPE),
#endif
#ifdef ENOPROTOOPT
  ERRNO(ENOPROTOOPT),
#endif
#ifdef EPROTONOSUPPORT
  ERRNO(EPROTONOSUPPORT),
#endif
#ifdef EAFNOSUPPORT
  ERRNO(EAFNOSUPPORT),
#endif
#ifdef EADDRINUSE
  ERRNO(EADDRINUSE),
#endif
#ifdef EADDRNOTAVAIL
  ERRNO(EADDRNOTAVAIL),
#endif
#ifdef ENETDOWN
  ERRNO(ENETDOWN),
#endif
#ifdef ENETUNREACH
  ERRNO(ENETUNREACH),
#endif
#ifdef ENETRESET
  ERRNO(ENETRESET),
#endif
#ifdef ECONNABORTED
  ERRNO(ECONNABORTED),
#endif
#ifdef ECONNRESET
  ERRNO(ECONNRESET),
#endif
#ifdef ENOBUFS
  ERRNO(ENOBUFS),
#endif
#ifdef EISCONN
  ERRNO(EISCONN),
#endif
#ifdef ENOTCONN
  ERRNO(ENOTCONN),
#endif
#ifdef ETIMEDOUT
  ERRNO(ETIMEDOUT),
#endif
#ifdef ECONNREFUSED
  ERRNO(ECONNREFUSED),
#endif
#ifdef EHOSTUNREACH
  ERRNO(EHOSTUNREACH),
#endif
#ifdef EALREADY
  ERRNO(EALREADY),
#endif
#ifdef EINPROGRESS
  ERRNO(EINPROGRESS),
#endif
#ifdef ECANCELED
  ERRNO(ECANCELED),
#endif
  { NULL, 0 }
};

/* SystemCallError.__errno_table -> [[name, number]..] */
static mrb_value
compat_errno_table(mrb_state *mrb, mrb_value self)
{
  mrb_value ary = mrb_ary_new(mrb);
  for (const struct compat_errno *e = compat_errnos; e->name; e++) {
    mrb_ary_push(mrb, ary, mrb_assoc_new(mrb, mrb_str_new_cstr(mrb, e->name), mrb_fixnum_value(e->no)));
  }
  return ary;
}

void
mrb_picoruby_cruby_compat_gem_init(mrb_state *mrb)
{
  struct RClass *process = mrb_define_module(mrb, "Process");
  mrb_define_module_function(mrb, process, "__clock", compat_clock, MRB_ARGS_REQ(1));
  struct RClass *sce = mrb_define_class(mrb, "SystemCallError", mrb->eStandardError_class);
  mrb_define_class_method(mrb, sce, "__errno_table", compat_errno_table, MRB_ARGS_NONE());
  /* $0 of a VM given no script (the browser's, the boards' apps): CRuby's
   * for a program read from standard input. Here rather than in mrblib: the
   * name "$0" has no presym, and a Ruby file naming it keeps its whole
   * symbol table in writable memory. */
  mrb_sym dollar0 = mrb_intern_lit(mrb, "$0");
  if (mrb_nil_p(mrb_gv_get(mrb, dollar0))) {
    mrb_gv_set(mrb, dollar0, mrb_str_new_lit(mrb, "-"));
  }
}

void
mrb_picoruby_cruby_compat_gem_final(mrb_state *mrb)
{
}
