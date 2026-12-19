# The TODO list: a JSON API on plain Rack and the one page that uses it.
#
#   rackup              (CRuby: then open http://localhost:9292/)
#
# The list is kept in data/todos.json beside this file.
require_relative "todo"

map "/api" do
  run TodoAPI.new(File.join(__dir__, "data", "todos.json"))
end

map "/" do
  use Rack::Static, urls: [""], root: File.join(__dir__, "public"), index: "index.html"
  run ->(env) { [404, { "content-type" => "text/plain" }, ["not found"]] }
end
