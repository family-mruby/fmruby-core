# Files of public/ handed out by Rack::Static; anything else goes to the app.
# The page loads a stylesheet, a script and seven pictures, which a browser
# asks for side by side.
use Rack::Static, urls: ["/css", "/js", "/img", "/index.html"], root: "public"

run lambda { |env|
  [302, { "location" => "index.html" }, []]
}
