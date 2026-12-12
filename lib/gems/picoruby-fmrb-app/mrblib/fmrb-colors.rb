# Per-app colour overrides: /home/colors.toml (the format and the rest of
# the module are in fmrb-colors-common.rb, shared with the Spinel apps).
#
# The mruby base's own part: section and set go through FmrbToml (the
# firmware's TOML reader). A file with a TOML error is not read at all and
# the theme stays (one log line says why). A colour name may be written
# without quotes -- FmrbToml hands an unquoted word back as its text -- and
# that is how set writes one.
module FmrbColors
  # { "bg" => 0x24, ... } for one section; empty when there is nothing to say.
  def self.section(name)
    out = {}
    conf = FmrbToml.load(PATH)
    sec = conf ? conf[name] : nil
    return out unless sec.is_a?(Hash)
    sec.each do |key, val|
      col = nil
      if val.is_a?(Integer)
        col = val & 0xFF if val >= 0
      elsif val.is_a?(String)
        col = to_color(val)
      end
      out[key] = col unless col.nil?
    end
    out
  end

  # Line-level edits (FmrbToml.update). value nil removes the key. Returns
  # true when the file holds it now.
  def self.set(section, key, value)
    v = value.nil? ? nil : FmrbToml.raw(to_text(value))
    !FmrbToml.update(PATH, { section + "." + key => v }).nil?
  end
end
