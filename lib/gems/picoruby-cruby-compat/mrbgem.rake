MRuby::Gem::Specification.new('picoruby-cruby-compat') do |spec|
  spec.license = 'MIT'
  spec.author  = 'Family mruby'
  spec.summary = "Small parts of CRuby's core and standard library for the mruby VM"
  spec.description = 'Set (in the order added), StringScanner, FileUtils and Dir.mktmpdir, StringIO, SecureRandom, CGI and URI form ' \
                     'decoding, a one-thread Mutex and ConditionVariable, Process.clock_gettime, ' \
                     'load(path, module), each_line(chomp:), Encoding.default_external=, ' \
                     'SystemCallError and Errno (the VM\'s File raises them), ruby2_keywords, Array#to_ary, ' \
                     'Encoding.find and name_list, Tempfile, Time#httpdate, URI::RFC2396_PARSER and the setters of a URI, ' \
                     'Thread.current and its variables, Queue and SizedQueue, Monitor and MonitorMixin, Gem::Version, ' \
                     'RbConfig, OpenSSL::HMAC and Digest, the names of Socket, Etc and Timeout, String#encode, at_exit, ' \
                     'File.stat, IO#readpartial and IO.copy_stream, File#getbyte and IO#putc, ' \
                     "TCPSocket.new with CRuby 3's arguments, a socket's getbyte, read and gets, IO.select that sees an ended " \
                     'connection, and socket reads and IO.select that let the threads of mruby-task-thread run while they wait. ' \
                     'Each is defined only where the VM does not have it already.'

  spec.add_conflict 'picoruby-mrubyc'
  # what this gem reopens, so it comes after them
  spec.add_dependency 'picoruby-require'
  spec.add_dependency 'picoruby-uri'
  # The boards' VM has its own IO and File (picoruby-fmrb-io, which
  # conflicts with mruby-io); what this gem adds to them is defined only
  # where they lack it.
  unless build.gems.any? { |g| g.name == 'picoruby-fmrb-io' }
    spec.add_dependency 'mruby-io', gemdir: "#{MRUBY_ROOT}/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-io"
  end
  spec.add_dependency 'mruby-dir', gemdir: "#{MRUBY_ROOT}/mrbgems/picoruby-mruby/lib/mruby/mrbgems/mruby-dir"

  # require "fileutils" and the others: the features are built in
  spec.require_features = %w[strscan fileutils tmpdir stringio securerandom cgi cgi/escape cgi/util thread set tempfile
                                monitor rbconfig openssl socket etc timeout io/nonblock io/wait]
end
