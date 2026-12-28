# mem.rb IP TEXT: the pool of the app in front, as the board counts it
TOP = File.expand_path("../../../../..", __dir__)
$LOAD_PATH.unshift "#{TOP}/tools"
require "json"; Dir["#{TOP}/tools/{fmrb_rd_http,lib/*rd*}.rb"].each { |f| require f }
r = FmrbRdHttp.request(ARGV[0], "GET", "/app/list")[1]
JSON.parse(r)["apps"].select { |a| a["name"].start_with?("Arm") }.each { |a| puts format("%-34s used %4d peak %4d of %4d KB, stack free %d", ARGV[1], *%w[mem_used mem_peak mem_total].map { |k| a[k] / 1024 }, a["stack_free"]) }
