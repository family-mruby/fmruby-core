# The selected app's pictures, fetched when asked for and shown over the
# window one at a time.
#
# A part of AppStoreApp (appstore.app.rb), read before it.
class AppStoreApp < FmrbApp
  # ---- the pictures -------------------------------------------------------
  #
  # The selected app's pictures over the whole window, one at a time: left
  # and right turn them, Esc or Space closes. A click on the left or right
  # quarter turns them too (a touch screen has no arrow keys), anywhere else
  # closes. The rest of the window does not answer while they are open.
  #
  # Each picture is fetched the first time it is shown and kept in PIC_DIR
  # until the lists are read again, so turning back costs no fetch. The
  # display side holds only the one being shown (create_image; its image
  # store has 8 places for the whole machine): turning to another lets it go
  # first, and closing lets it go. Not draw_picture: that refuses a picture
  # past 65,536 pixels, which a 426x240 capture already is, and shrinks only
  # by whole steps. draw_image shrinks by any factor, so a picture larger
  # than the window is shrunk to fit it, and one that fits is shown as it is.

  # No pictures in the list (doc/store_pictures, 2026-12-15): the selected
  # app's pictures are shown at their size over the window, one at a time,
  # when Space or Pictures asks for them -- and fetched only then.
  #
  # Retro has none at all. Its display is on the far side of a UART and every
  # picture has to cross it before it can be drawn, which is not worth it to
  # look at a list.
  def pictures?
    @env != "retro"
  end

  def open_pictures
    a = current
    return if a.nil? || !pictures?
    imgs = images_of(a)
    if imgs.empty?
      @note = tr("#{a['name']} has no pictures", "#{plain_name(a)} の画像はありません")
      return
    end
    if @job
      @note = tr("pictures after the install", "画像はインストールの後で見られます")
      return
    end
    @pic = { app: a, imgs: imgs, i: 0, n: imgs.size, ask: false, req: nil, img: nil, w: 0, h: 0, err: nil }
    show_picture
  end

  # The paths of a's pictures (its I lines). A list from before those names
  # only the thumbnail, <name>.thumb.png, made from the app's picture
  # <name>.png: that one is its picture.
  def images_of(a)
    out = []
    pos = a["list"].body_at(a["at"])
    while out.size < PIC_MAX_COUNT && (r = a["list"].next_line(73, pos)) # I
      out << r[0][1].to_s
      pos = r[1]
    end
    t = a["thumb_path"].to_s
    out << t[0, t.length - 10].to_s + ".png" if out.empty? && t.end_with?(".thumb.png")
    out
  end

  def close_pictures
    drop_picture_image
    @pic = nil
    # The widgets were not drawn while the pictures covered them.
    @ui.invalidate_all
  end

  def turn_picture(d)
    pic = @pic
    i = pic[:i] + d
    return false if i < 0 || i >= pic[:n]
    return false if pic[:req] || pic[:ask]
    pic[:i] = i
    show_picture
    true
  end

  def picture_file(pic)
    a = pic[:app]
    "#{PIC_DIR}/#{a['src_i']}_#{a['id']}_#{pic[:i]}.png"
  end

  # The picture pic[:i]: from PIC_DIR when it was fetched before, otherwise
  # asked for from on_update (step_picture), so that "loading..." is on the
  # screen first -- on a board the request holds the app until it is answered.
  def show_picture
    pic = @pic
    drop_picture_image
    pic[:err] = nil
    path = picture_file(pic)
    if File.exist?(path)
      load_picture(path)
      return
    end
    pic[:ask] = true
  end

  # true when the picture asked for has come (or failed), to be drawn.
  def step_picture
    pic = @pic
    return false if pic.nil?
    if pic[:ask]
      pic[:ask] = false
      a = pic[:app]
      path = pic[:imgs][pic[:i]]
      begin
        Dir.mkdir("/cache/app") unless Dir.exist?("/cache/app")
        Dir.mkdir(PIC_DIR) unless Dir.exist?(PIC_DIR)
      rescue => e
        pic[:err] = tr("cannot keep it: #{e.message}", "保存できません: #{e.message}")
        return true
      end
      pic[:req] = FmrbDownload.new(a["src"].to_s + a["base"].to_s + path, picture_file(pic), PIC_MAX_BYTES)
    end
    req = pic[:req]
    return false if req.nil?
    return false unless req.done?
    pic[:req] = nil
    path = picture_file(pic)
    pic[:err] = if req.write_error
                  tr("cannot keep it: #{req.write_error}", "保存できません: #{req.write_error}")
                elsif req.bytes > PIC_MAX_BYTES
                  tr("#{req.bytes} bytes, more than #{PIC_MAX_BYTES}", "上限の #{PIC_MAX_BYTES} バイトを超えています")
                elsif !req.ok?
                  req.error
                end
    if pic[:err]
      # Not left half: a file that is there is not fetched again
      begin
        File.delete(path) if File.exist?(path)
      rescue => e
        Log.warn("appstore: #{path}: #{e.message}")
      end
      return true
    end
    load_picture(path)
    true
  end

  # Onto the display side: the size from the file's head (the simulator's
  # display answers a picture larger than its screen with the screen's size),
  # then the one image.
  def load_picture(path)
    pic = @pic
    info = @gfx.picture_info(path)
    if info.nil?
      pic[:err] = tr("not a picture", "画像ではありません")
      return
    end
    @gfx.sync_file(path)
    img = @gfx.create_image(path)
    if img.nil?
      pic[:err] = tr("the display could not read it", "表示の側で読めませんでした")
      return
    end
    pic[:img] = img[:id]
    pic[:w] = info[:width].to_i
    pic[:h] = info[:height].to_i
    Log.info("appstore: picture #{pic[:i] + 1}/#{pic[:n]} of #{pic[:app]['id']}, #{pic[:w]}x#{pic[:h]}")
  end

  def drop_picture_image
    pic = @pic
    return if pic.nil? || pic[:img].nil?
    @gfx.delete_image(pic[:img])
    pic[:img] = nil
  end

  def draw_pictures
    pic = @pic
    w = area_w
    h = area_h - PIC_FOOT
    @gfx.fill_rect(0, 0, w, area_h, theme_bg)
    if pic[:img]
      s = 1.0
      sx = w.to_f / pic[:w]
      sy = h.to_f / pic[:h]
      s = sx if sx < s
      s = sy if sy < s
      dw = (pic[:w] * s).to_i
      dh = (pic[:h] * s).to_i
      @gfx.draw_image(pic[:img], x: (w - dw) / 2, y: (h - dh) / 2, scale_x: s)
    else
      line = if pic[:err]
               tr("could not load it: #{pic[:err]}", "読み込めませんでした: #{pic[:err]}")
             else
               tr("loading...", "読み込み中...")
             end
      put_text(4, h / 2 - 4, fit_text(line, w - 8), pic[:err] ? theme_border : theme_fg)
    end
    fy = area_h - PIC_FOOT + 2
    count = "#{pic[:i] + 1}/#{pic[:n]}"
    cx = w - resize_corner - 2 - count.length * 6
    name = shown_name(pic[:app])
    hint = pic[:n] > 1 ? "#{name}  <- -> Esc" : "#{name}  Esc"
    @gfx.draw_text(2, fy, fit_text(hint, cx - 8), theme_fg, theme_bg, mixed: hint.bytesize != hint.length)
    @gfx.draw_text(cx, fy, count, theme_fg, theme_bg)
  end

  def picture_event(ev)
    t = ev[:type]
    if t == :key_down
      sc = ev[:scancode]
      if sc == FmrbConst::KEY_ESC || sc == FmrbConst::KEY_SPACE
        close_pictures
        draw_screen
      elsif sc == FmrbConst::KEY_LEFT || sc == FmrbConst::KEY_RIGHT
        draw_screen if turn_picture(sc == FmrbConst::KEY_LEFT ? -1 : 1)
      end
      return
    end
    return unless t == :mouse_up && ev[:button] == 1
    x = ev[:x].to_i
    if x < area_w / 4
      draw_screen if turn_picture(-1)
    elsif x >= area_w - area_w / 4
      draw_screen if turn_picture(1)
    else
      close_pictures
      draw_screen
    end
  end

  # The pictures fetched before: by a store that ran before (and the 32x24
  # thumbnails of the stores before 2026-12), or from the lists as they were
  # before they were read again. A list may have changed a picture under the
  # same name, so the folder is emptied whenever the lists are read.
  def sweep_pictures
    return unless Dir.exist?(PIC_DIR)
    names = Dir.children(PIC_DIR)
    i = 0
    while i < names.size
      File.delete("#{PIC_DIR}/#{names[i]}")
      i += 1
    end
  rescue => e
    Log.warn("appstore: cleaning #{PIC_DIR}: #{e.message}")
  end

end
