# The smallest Rack app: a lambda that takes the env and returns
# [status, headers, body]. Change the text and press Run.
run lambda { |env|
  html = <<~HTML
    <h1>Hello from config.ru</h1>
    <p>#{env["REQUEST_METHOD"]} #{env["PATH_INFO"]} (SCRIPT_NAME: #{env["SCRIPT_NAME"]})</p>
    <p>Ruby #{RUBY_VERSION} (#{RUBY_ENGINE})</p>
  HTML
  [200, { "content-type" => "text/html; charset=utf-8" }, [html]]
}
