# rakelib/remote_usb.rake
# Boards on a Linux PC on the LAN (USB_HOST in .env), borrowed over
# usbip, with per-port power by uhubctl there. The work is done by
# tools/fmrb_remote_usb.rb; these tasks only pass the selection on.
# rake attach / detach (device.rake) come here when USB_HOST is set.

REMOTE_USB_TOOL = File.expand_path("../tools/fmrb_remote_usb.rb", __dir__)

def remote_usb(*args)
  sh "ruby", REMOTE_USB_TOOL, *args.compact
end

# BUSID=x-y.z or VIDPID=xxxx:yyyy (one) picks the board; without them the tool
# takes the only board lent, or those matching VIDPID (.env or config/build.env).
def remote_usb_selection
  ENV["BUSID"] || (ENV["VIDPID"] && !ENV["VIDPID"].include?(",") ? ENV["VIDPID"] : nil)
end

namespace :remote do
  desc "List the boards the USB host (USB_HOST) lends, and those attached here"
  task :list do
    remote_usb("status")
  end

  desc "Attach boards from the USB host over usbip (BUSID=... or the only one / VIDPID)"
  task :attach do
    remote_usb("attach", remote_usb_selection)
  end

  desc "Detach boards borrowed from the USB host (BUSID=... or all of them)"
  task :detach do
    remote_usb("detach", ENV["BUSID"])
  end

  desc "Keep a board on the USB host (BUSID=...): rake flash and the serial capture run there " \
       "at its own USB speed, it is no longer lent over usbip"
  task :local do
    remote_usb("local", ENV["BUSID"] || abort("BUSID=... (rake remote:list)"))
  end

  desc "Lend a board kept on the USB host over usbip again (BUSID=...)"
  task :lend do
    remote_usb("lend", ENV["BUSID"] || abort("BUSID=... (rake remote:list)"))
  end

  desc "Show the serial log of a board kept on the USB host (BUSID=..., TAIL=100)"
  task :log do
    remote_usb("log", ENV["BUSID"], "--tail", ENV["TAIL"] || "100")
  end

  desc "Power-cycle a board's hub port on the USB host and attach it again " \
       "(BUSID=...; WAIT=seconds off, default 3). Stop any serial capture first."
  task :power_cycle do
    remote_usb("power", "cycle", remote_usb_selection, *(ENV["WAIT"] ? ["--wait", ENV["WAIT"]] : []))
  end
end
