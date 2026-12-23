# Constants of other files: test/consts/lookups.rb with what tools/paotconsts
# says of values.rb. Every method gives what CRuby and mruby give for it, and
# the n_ ones are refused with the text above them.
def consts
  dir = "#{__dir__}/consts"
  text = Harness.sh(RbConfig.ruby, "#{Harness::GEM}/tools/paotconsts", "#{dir}/values.rb", "#{dir}/lookups.rb")
  FileUtils.mkdir_p(Harness::WORK)
  File.write("#{Harness::WORK}/consts.txt", text)
  source = File.read("#{dir}/lookups.rb")
  notes = Harness.compile("consts", source, consts: "#{Harness::WORK}/consts.txt")
  scope = []
  defs = source.lines.each_with_object([]) do |l, list|
    case l
    when /^( *)(?:class|module) ([\w:]+)/ then scope = [*scope[0...$1.size / 2], $2]
    when /^( *)def (\w+)(\(i\))?/ then list << [scope[0...$1.size / 2].join("::"), $2, $3 ? [0, 1, 2] : [nil]]
    end
  end
  no, yes = defs.partition { |_, m, _| m.start_with?("n_") }
  no.each do |cls, m, _|
    want = source[/# ([^\n]*)\n *# @native\n[^\n]*\n *def #{m}\b/, 1]
    got = notes.map { |n| n[/\A\d+: #{cls}##{m}: (.*)/, 1] }.compact.first
    check(got&.start_with?(want), "consts: #{m} is refused", "wanted: #{want}\ngot: #{got.inspect}")
  end
  check(notes.size == no.size, "consts: nothing else is refused", notes.join("\n"))
  cases = yes.flat_map do |cls, m, args|
    args.each_with_index.map { |a, i| Harness::Case.new(id: "#{cls.delete(":")}_#{m}#{i}", cls: cls, meth: m, args: [a].compact, iv: {}) }
  end
  c = Harness.run_c("consts", cases)
  Harness.engines.each do |en|
    ruby = Harness.run_ruby("consts", File.read("#{dir}/values.rb") + source, cases, en)
    cases.each { |k| check(c[k.id].start_with?("ok") && c[k.id] == ruby[k.id], "consts: #{k.cls}##{k.meth} (#{en})", "C:    #{c[k.id]}\nRuby: #{ruby[k.id]}") }
  end
  plain = Harness.compile("consts_without", source)
  check(plain.any? { |n| n.include?("Plain#top: TOP is not a constant of this class (in this file)") } && plain.any? { |n| n.include?("Plain#wide: only constants of this class") },
        "consts: refused without --consts", plain.join("\n"))
  puts "consts: #{cases.size} cases, #{no.size} refused"
end
