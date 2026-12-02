#!/bin/sh
# WSL (the development PC): borrow the boards the USB host PC lends over
# usbip, for tools/fmrb_remote_usb.rb. Run once with sudo in your own WSL
# terminal:
#
#   sudo sh setup_wsl.sh [user]
#
#   user  who may attach and detach without a password (default: the sudo caller)
#
# Then put USB_HOST=<ssh alias or address> in fmruby-core/.env (not tracked); the
# alias needs key login (ssh runs uhubctl there).
set -e
USER_NAME="${1:-$SUDO_USER}"
if [ -z "$USER_NAME" ]; then
  echo "usage: sudo sh $0 [user]" >&2
  exit 2
fi
apt-get install -y linux-tools-generic hwdata
USBIP=$(ls /usr/lib/linux-tools/*/usbip | sort -V | tail -1)
ln -sf "$USBIP" /usr/local/sbin/usbip-client
# Attach and detach without a password (only this program, only these subcommands).
cat > /etc/sudoers.d/usbip-client <<SUDO
$USER_NAME ALL=(root) NOPASSWD: /usr/local/sbin/usbip-client attach *, /usr/local/sbin/usbip-client detach *, /usr/local/sbin/usbip-client port, /sbin/modprobe vhci-hcd
SUDO
chmod 440 /etc/sudoers.d/usbip-client
visudo -c -f /etc/sudoers.d/usbip-client
modprobe vhci-hcd
echo "done"
