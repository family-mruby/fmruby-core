#---fmrb
# app_screen_name = "Packer"
# movable = true
#---
# packer.app.rb - for away.mjs: puts an app in /app/usr where it arrives.
class PackerApp < FmrbApp
  APP = "class BroughtApp < FmrbApp\nend\n"

  def on_restore
    Dir.mkdir("/app/usr/brought")
    File.open("/app/usr/brought/brought.app.rb", "w") { |f| f.write(APP) }
  end
end
