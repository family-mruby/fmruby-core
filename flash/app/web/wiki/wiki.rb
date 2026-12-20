# A small wiki on Sinatra: pages written in Markdown, kept as files
# (data/NAME.md beside this file), listed, shown, created and edited.
#
#   rackup              (CRuby: then open http://localhost:9292/)
require "sinatra/base"
require_relative "markdown"

class Wiki < Sinatra::Base
  set :root, __dir__
  DATA = File.join(__dir__, "data")

  helpers do
    def page_file(name)
      File.join(DATA, "#{name}.md")
    end

    # a name a file may take: no slash, not starting with a dot, not too long
    def valid?(name)
      !name.empty? && name.size <= 60 && !name.include?("/") && !name.include?("\\") && !name.start_with?(".")
    end

    # a path in the app with the app's own path (SCRIPT_NAME) in front,
    # without the scheme and host
    def link(path)
      url(path, false)
    end

    def page_url(name, *rest)
      link(["/wiki/#{Rack::Utils.escape_path(name)}", *rest].join("/"))
    end

    # the name of the request's page, or a 400 page
    def name!
      name = params[:name].to_s
      halt 400, erb(:bad, locals: { name: name }) unless valid?(name)
      name
    end

    def h(s)
      Rack::Utils.escape_html(s)
    end

    def pages
      return [] unless Dir.exist?(DATA)

      Dir.children(DATA).select { |f| f.end_with?(".md") }.map { |f| f.delete_suffix(".md") }.sort
    end
  end

  get "/" do
    erb :index
  end

  post "/new" do
    params[:name] = params[:name].to_s.strip
    redirect page_url(name!, "edit"), 303
  end

  get "/wiki/:name" do
    @name = name!
    file = page_file(@name)
    @text = File.exist?(file) ? File.read(file) : nil
    status 404 unless @text
    erb :show
  end

  get "/wiki/:name/edit" do
    @name = name!
    file = page_file(@name)
    @text = File.exist?(file) ? File.read(file) : "# #{@name}\n\n"
    erb :edit
  end

  post "/wiki/:name" do
    name = name!
    Dir.mkdir(DATA) unless Dir.exist?(DATA)
    File.write(page_file(name), params[:text].to_s.gsub("\r\n", "\n"))
    redirect page_url(name), 303
  end

  post "/wiki/:name/delete" do
    file = page_file(name!)
    File.delete(file) if File.exist?(file)
    redirect link("/"), 303
  end
end
