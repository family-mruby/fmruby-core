#!/bin/sh
# USB host PC (Linux on the LAN): lend the boards plugged into it to the
# development PC over usbip (TCP 3240), and let the user switch the hub's
# ports with uhubctl. Run once with sudo:
#
#   sudo sh setup_host.sh <lan>/24 [user]
#
#   <lan>/24  the LAN allowed to reach usbipd, e.g. 192.0.2.0/24
#   user      who may run uhubctl without root (default: the sudo caller)
#
# Needs: linux-tools (usbip, usbipd), uhubctl, rsync, ruby and python3-venv
# (the boards kept on this PC are flashed and logged here), e.g.
#   apt-get install linux-tools-generic hwdata uhubctl rsync ruby python3-venv
# Afterwards, from the development PC (no sudo): ruby tools/fmrb_remote_usb.rb setup
# The uhubctl rule below is for Realtek hub chips (VID 0bda); change
# HUB_VID for another hub (uhubctl -v lists what it supports).
set -e
LAN="$1"
USER_NAME="${2:-$SUDO_USER}"
HUB_VID="${HUB_VID:-0bda}"
if [ -z "$LAN" ] || [ -z "$USER_NAME" ]; then
  echo "usage: sudo sh $0 <lan>/24 [user]" >&2
  exit 2
fi
USER_HOME=$(getent passwd "$USER_NAME" | cut -d: -f6)
USBIPD=$(ls /usr/lib/linux-tools/*/usbipd | sort -V | tail -1)
USBIP=$(ls /usr/lib/linux-tools/*/usbip | sort -V | tail -1)

# 1. The kernel module that lends a device, now and at every boot.
modprobe usbip-host
echo usbip-host > /etc/modules-load.d/usbip.conf

# 2. The lending daemon as a service.
cat > /etc/systemd/system/usbipd.service <<UNIT
[Unit]
Description=usbip daemon (lends USB devices to the LAN)
After=network-online.target
[Service]
ExecStartPre=/sbin/modprobe usbip-host
ExecStart=$USBIPD
Restart=on-failure
[Install]
WantedBy=multi-user.target
UNIT

# 3. Lend the boards whenever they are plugged in (again after a power cycle):
#    CH343 (1a86:55d3), CH340 (1a86:7523), ESP32 USB Serial/JTAG (303a:1001).
#    Not those kept here (local mode: the bus ids in the user's
#    ~/.config/fmrb-usbhost/local, written by tools/remote_usb/fmrb_usbhost.rb).
cat > /usr/local/sbin/usbip-bind-board <<BIND
#!/bin/sh
# Called by udev with the device's bus id: bind it for lending (quietly when already bound),
# unless it is kept on this PC.
grep -qs "^\$1\\( \\|\$\\)" "$USER_HOME/.config/fmrb-usbhost/local" && exit 0
sleep 1
$USBIP bind -b "\$1" >/dev/null 2>&1 || true
BIND
chmod 755 /usr/local/sbin/usbip-bind-board
cat > /etc/udev/rules.d/90-usbip-boards.rules <<'RULES'
ACTION=="add", SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="1a86", ATTR{idProduct}=="55d3", RUN+="/usr/local/sbin/usbip-bind-board %k"
ACTION=="add", SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="1a86", ATTR{idProduct}=="7523", RUN+="/usr/local/sbin/usbip-bind-board %k"
ACTION=="add", SUBSYSTEM=="usb", ENV{DEVTYPE}=="usb_device", ATTR{idVendor}=="303a", ATTR{idProduct}=="1001", RUN+="/usr/local/sbin/usbip-bind-board %k"
RULES

# 4. uhubctl without root (the udev rule from uhubctl's README).
cat > /etc/udev/rules.d/52-usb-hub-power.rules <<RULES
SUBSYSTEM=="usb", DRIVER=="hub|usb", ATTR{idVendor}=="$HUB_VID", MODE="0664", GROUP="plugdev", RUN+="/bin/sh -c \"chmod -f 666 \$sys\$devpath/*-port*/disable || true\""
RULES
usermod -aG plugdev,dialout "$USER_NAME"

# 4b. Switching a board between lent and kept here (usbip bind / unbind)
#     without a password, and nothing else as root.
USBIP_CMD=$(command -v usbip || echo "$USBIP")
cat > /etc/sudoers.d/fmrb-usbip <<SUDO
$USER_NAME ALL=(root) NOPASSWD: $USBIP_CMD bind *, $USBIP_CMD unbind *
SUDO
chmod 440 /etc/sudoers.d/fmrb-usbip
visudo -cf /etc/sudoers.d/fmrb-usbip

# 5. The firewall: usbip only from the LAN. firewalld or ufw, whichever runs.
if command -v firewall-cmd >/dev/null 2>&1 && firewall-cmd --state >/dev/null 2>&1; then
  ZONE=$(firewall-cmd --get-default-zone)
  firewall-cmd --permanent --zone="$ZONE" \
    --add-rich-rule="rule family=ipv4 source address=$LAN port port=3240 protocol=tcp accept"
  firewall-cmd --reload
elif command -v ufw >/dev/null 2>&1 && ufw status | grep -q "Status: active"; then
  ufw allow from "$LAN" to any port 3240 proto tcp
else
  echo "no active firewalld or ufw: TCP 3240 is left as it is" >&2
fi

udevadm control --reload
udevadm trigger --subsystem-match=usb
systemctl daemon-reload
systemctl enable --now usbipd.service
sleep 2
# Bind what is plugged in now (not the boards kept here).
for d in $($USBIP list -l | sed -n 's/^ - busid \([^ ]*\) (\(1a86:55d3\|1a86:7523\|303a:1001\)).*/\1/p'); do
  grep -qs "^$d\( \|\$\)" "$USER_HOME/.config/fmrb-usbhost/local" && continue
  $USBIP bind -b "$d" || true
done
systemctl is-active usbipd.service
$USBIP list -r 127.0.0.1 || true
echo "done (log out and in once for the plugdev group)"
