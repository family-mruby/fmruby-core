# SystemCallError and the Errno classes, as CRuby has them. The class itself
# is made by the C half (src/compat.c) with the errno numbers of this
# platform; once it is there, the VM's own C (mrb_sys_fail: File, Dir, IO)
# calls SystemCallError._sys_fail, so a file that is not there raises
# Errno::ENOENT here as in CRuby (without it: RuntimeError "errno: 2 - ...").
class SystemCallError
  attr_reader :errno

  # SystemCallError.new(msg, errno) makes the Errno class of errno, as CRuby's does
  def self.new(msg = nil, errno = nil, *rest)
    if equal?(SystemCallError) && errno.is_a?(Integer) && (k = Errno.__class_of(errno))
      return k.new(msg)
    end

    super
  end

  def initialize(msg = nil, errno = nil, *)
    @errno = errno.is_a?(Integer) ? errno : (self.class.const_defined?(:Errno) ? self.class::Errno : nil)
    desc = Errno.__message_of(@errno, self.class)
    super(msg.nil? ? desc : "#{desc} - #{msg}")
  end

  # mrb_sys_fail (src/error.c of mruby) calls this with errno and what failed
  def self._sys_fail(no, mesg = nil)
    k = Errno.__class_of(no)
    raise(k ? k.new(mesg) : SystemCallError.new(mesg, no))
  end
end

module Errno
  # strerror's words (glibc's), for the names this table knows
  MESSAGES = {
    "EPERM" => "Operation not permitted", "ENOENT" => "No such file or directory", "ESRCH" => "No such process",
    "EINTR" => "Interrupted system call", "EIO" => "Input/output error", "ENXIO" => "No such device or address",
    "E2BIG" => "Argument list too long", "ENOEXEC" => "Exec format error", "EBADF" => "Bad file descriptor",
    "ECHILD" => "No child processes", "EAGAIN" => "Resource temporarily unavailable",
    "ENOMEM" => "Cannot allocate memory", "EACCES" => "Permission denied", "EFAULT" => "Bad address",
    "EBUSY" => "Device or resource busy", "EEXIST" => "File exists", "EXDEV" => "Invalid cross-device link",
    "ENODEV" => "No such device", "ENOTDIR" => "Not a directory", "EISDIR" => "Is a directory",
    "EINVAL" => "Invalid argument", "ENFILE" => "Too many open files in system", "EMFILE" => "Too many open files",
    "ENOTTY" => "Inappropriate ioctl for device", "ETXTBSY" => "Text file busy", "EFBIG" => "File too large",
    "ENOSPC" => "No space left on device", "ESPIPE" => "Illegal seek", "EROFS" => "Read-only file system",
    "EMLINK" => "Too many links", "EPIPE" => "Broken pipe", "EDOM" => "Numerical argument out of domain",
    "ERANGE" => "Numerical result out of range", "EDEADLK" => "Resource deadlock avoided",
    "ENAMETOOLONG" => "File name too long", "ENOLCK" => "No locks available", "ENOSYS" => "Function not implemented",
    "ENOTEMPTY" => "Directory not empty", "ELOOP" => "Too many levels of symbolic links",
    "ENOTSUP" => "Operation not supported", "EOPNOTSUPP" => "Operation not supported",
    "EOVERFLOW" => "Value too large for defined data type", "EILSEQ" => "Invalid or incomplete multibyte or wide character",
    "ENOTSOCK" => "Socket operation on non-socket", "EDESTADDRREQ" => "Destination address required",
    "EMSGSIZE" => "Message too long", "EPROTOTYPE" => "Protocol wrong type for socket",
    "ENOPROTOOPT" => "Protocol not available", "EPROTONOSUPPORT" => "Protocol not supported",
    "EAFNOSUPPORT" => "Address family not supported by protocol", "EADDRINUSE" => "Address already in use",
    "EADDRNOTAVAIL" => "Cannot assign requested address", "ENETDOWN" => "Network is down",
    "ENETUNREACH" => "Network is unreachable", "ENETRESET" => "Network dropped connection on reset",
    "ECONNABORTED" => "Software caused connection abort", "ECONNRESET" => "Connection reset by peer",
    "ENOBUFS" => "No buffer space available", "EISCONN" => "Transport endpoint is already connected",
    "ENOTCONN" => "Transport endpoint is not connected", "ETIMEDOUT" => "Connection timed out",
    "ECONNREFUSED" => "Connection refused", "EHOSTUNREACH" => "No route to host",
    "EALREADY" => "Operation already in progress", "EINPROGRESS" => "Operation now in progress",
    "ECANCELED" => "Operation canceled"
  }.freeze

  @by_number = {}

  def self.__class_of(no) = @by_number[no]

  def self.__message_of(no, klass)
    name = klass.name.to_s.split("::").last
    return MESSAGES[name] if MESSAGES[name]
    return "unknown error" if no.nil?

    "Unknown error #{no}"
  end

  SystemCallError.__errno_table.each do |name, no|
    if (same = @by_number[no])
      # EWOULDBLOCK is EAGAIN, EOPNOTSUPP is ENOTSUP where the numbers agree (as in CRuby)
      const_set(name, same)
      next
    end
    k = Class.new(SystemCallError)
    k.const_set(:Errno, no)
    const_set(name, k)
    @by_number[no] = k
  end

  # CRuby's Errno::NOERROR (errno 0)
  NOERROR = Class.new(SystemCallError)
  NOERROR.const_set(:Errno, 0)
end

# EOFError, which CRuby has in its core (Sinatra's request parsing rescues
# it). The boards define it with their socket gem; a VM without one (the
# browser build, doc/rack_server N11b) gets it here, under IOError as in CRuby.
unless Object.const_defined?(:EOFError)
  class EOFError < (Object.const_defined?(:IOError) ? IOError : StandardError); end
end
