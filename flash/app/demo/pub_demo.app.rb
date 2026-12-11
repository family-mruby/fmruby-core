# PubSub Demo - Publisher
# Click the button to publish a message to "demo" topic

class PubDemoApp < FmrbApp
  TOPIC = "demo"

  def on_create
    @count = 0
    # FmrbUI draws the widgets, tells which one was clicked and presents.
    # Coordinates are the user area's, as @gfx draws.
    @ui = FmrbUI.new(self)
    @ui.label(:sent, 4, 4, 150, 8, "Sent: 0")
    @ui.button(:publish, 29, 19, 100, 24, "Publish", accent: FmrbGfx::BLUE)
    draw_screen
  end

  # The whole window: clear_user_area puts the frame back and marks the
  # widgets for redrawing; flush draws them and presents.
  def draw_screen
    clear_user_area
    @ui.flush
  end

  def on_event(ev)
    if @ui.handle(ev) == :publish
      @count += 1
      publish(TOPIC, {"msg" => "hello", "n" => @count})
      @ui.set_text(:sent, "Sent: #{@count}")
    end
    @ui.flush   # also puts the button back after a press
  end

  def on_update
    100
  end

  # Started from a checkpoint image (doc/checkpoint; this app is not declared
  # movable yet): the window is new and empty, and this app draws only when
  # something happens.
  def on_restore
    draw_screen
  end
end
