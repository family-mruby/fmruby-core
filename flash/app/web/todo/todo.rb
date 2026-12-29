# A TODO list as a JSON API on plain Rack (no framework): the list is kept
# in one JSON file, read and written on every request.
#
#   GET    /todos         [{"id": 1, "title": "...", "done": false}, ...]
#   POST   /todos         {"title": "..."} -> 201 and the new item
#   PATCH  /todos/ID      {"done": true} (or "title") -> the item
#   DELETE /todos/ID      -> 204
#
# Mounted at /api by config.ru, so the page asks api/todos.
require "json"
require "rack"

class TodoAPI
  def initialize(file)
    @file = file
  end

  def call(env)
    req = Rack::Request.new(env)
    method = req.request_method
    path = req.path_info
    if path == "/todos" && method == "GET"
      json(200, load)
    elsif path == "/todos" && method == "POST"
      title = body(req)["title"].to_s.strip
      return json(422, { "error" => "title is empty" }) if title.empty?

      list = load
      item = { "id" => (list.map { |t| t["id"] }.max || 0) + 1, "title" => title, "done" => false }
      save(list << item)
      json(201, item)
    elsif (id = item_id(path))
      item_call(method, id, req)
    else
      json(404, { "error" => "not found" })
    end
  rescue JSON::JSONError
    json(400, { "error" => "the body is not JSON" })
  end

  private

  # "/todos/12" is 12; anything else nil. Written out by hand, so that the
  # app does not set up Regexp for this one line.
  def item_id(path)
    return nil unless path.start_with?("/todos/")
    digits = path[7, path.length - 7]
    return nil if digits.empty?
    i = 0
    while i < digits.bytesize
      b = digits.getbyte(i)
      return nil if b < 48 || b > 57
      i += 1
    end
    digits.to_i
  end

  def item_call(method, id, req)
    list = load
    item = list.find { |t| t["id"] == id }
    return json(404, { "error" => "no todo #{id}" }) unless item

    case method
    when "PATCH"
      b = body(req)
      item["done"] = b["done"] ? true : false if b.key?("done")
      item["title"] = b["title"].to_s.strip if b.key?("title")
      save(list)
      json(200, item)
    when "DELETE"
      save(list.reject { |t| t["id"] == id })
      [204, {}, []]
    else
      json(405, { "error" => "#{method} is not taken here" })
    end
  end

  def body(req)
    h = JSON.parse(req.body.read)
    raise JSON::JSONError, "not an object" unless h.is_a?(Hash)

    h
  end

  def json(status, obj)
    [status, { "content-type" => "application/json" }, [JSON.generate(obj)]]
  end

  def load
    File.exist?(@file) ? JSON.parse(File.read(@file)) : []
  end

  def save(list)
    Dir.mkdir(File.dirname(@file)) unless Dir.exist?(File.dirname(@file))
    File.write(@file, JSON.generate(list))
  end
end
