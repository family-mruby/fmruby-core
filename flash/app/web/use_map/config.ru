# Middleware with `use`: each wraps the app below it. Stamp is our own;
# Rack::ETag and Rack::ContentLength come with rack. `map` hands a path to
# another app.
class Stamp
  def initialize(app, label)
    @app = app
    @label = label
  end

  def call(env)
    status, headers, body = @app.call(env)
    headers["x-stamp"] = @label
    [status, headers, body]
  end
end

use Stamp, "made by Stamp"
use Rack::ETag
use Rack::ContentLength

map "/api" do
  run ->(env) { [200, { "content-type" => "application/json" }, ['{"path":"' + env["PATH_INFO"] + '"}']] }
end

run lambda { |env|
  html = <<~HTML
    <h1>use and map</h1>
    <p>Look at the headers of this page: x-stamp, etag, content-length
      (in the playground: "Send a request" under this frame; with rackup: curl -i http://localhost:9292/).</p>
    <p><a href="api/hello">api/hello</a> goes to the app under map "/api".</p>
  HTML
  [200, { "content-type" => "text/html; charset=utf-8" }, [html]]
}
