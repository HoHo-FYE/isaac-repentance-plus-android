#!/bin/bash
# USB Ethernet (RNDIS + ECM) over the OTG port on the RG52 Mini.
#
# Run it once from the Ports menu. It builds a USB gadget in configfs, binds it
# to the OTG controller, gives the new interface 192.168.7.1/24 and makes sure
# sshd is running. Then the console is reachable over the USB cable:
#
#     ssh ark@192.168.7.1      (password: ark)
#
# On the PC a "USB Ethernet / RNDIS" adapter appears. If it does not get an
# address by itself, give it 192.168.7.2/255.255.255.0 by hand.
#
# Everything this script does is appended to usbnet.log next to it. The gadget
# stays up after the script exits; run it again after a reboot.

HERE="$(cd "$(dirname "$0")" && pwd)"
LOG="$HERE/usbnet.log"
exec >> "$LOG" 2>&1
say() { echo "[usbnet $(date +%H:%M:%S)] $*"; }

say "== start (uid $(id -u))"

SUDO=""
if [ "$(id -u)" != 0 ]; then
  if sudo -n true 2>/dev/null; then SUDO="sudo -n"; else
    say "FAILED: not root and sudo needs a password"
    sleep 6; exit 1
  fi
fi

mountpoint -q /sys/kernel/config || $SUDO mount -t configfs none /sys/kernel/config
if [ ! -d /sys/kernel/config/usb_gadget ]; then
  say "FAILED: the kernel has no libcomposite (configfs usb_gadget missing)"
  sleep 6; exit 1
fi

UDC=""
for u in /sys/class/udc/*; do
  [ -e "$u" ] || continue
  UDC=$(basename "$u")
  break
done
if [ -z "$UDC" ]; then
  say "FAILED: no UDC -- the OTG port is in host mode (or the controller is off)"
  sleep 6; exit 1
fi
say "UDC=$UDC state=$(cat /sys/class/udc/$UDC/state 2>/dev/null)"

CFG=/sys/kernel/config/usb_gadget/arknet
if [ -d "$CFG" ]; then
  say "removing the gadget from an earlier run"
  [ -f "$CFG/UDC" ] && $SUDO sh -c "echo '' > $CFG/UDC" 2>/dev/null
  sleep 1
  $SUDO rm -rf "$CFG"
fi

set -e
$SUDO mkdir -p "$CFG"
$SUDO sh -c "echo 0x1d6b > $CFG/idVendor"          # Linux Foundation
$SUDO sh -c "echo 0x0104 > $CFG/idProduct"         # Multifunction Composite
$SUDO mkdir -p "$CFG/strings/0x409"
$SUDO sh -c "echo rg52mini > $CFG/strings/0x409/serialnumber"
$SUDO sh -c "echo ArkOS > $CFG/strings/0x409/manufacturer"
$SUDO sh -c "echo 'ArkOS USB Ethernet' > $CFG/strings/0x409/product"
$SUDO mkdir -p "$CFG/configs/c.1/strings/0x409"
$SUDO sh -c "echo 'RNDIS + ECM' > $CFG/configs/c.1/strings/0x409/configuration"
$SUDO sh -c "echo 500 > $CFG/configs/c.1/MaxPower"

# RNDIS is what Windows binds to; ECM gives Linux/macOS a driverless path.
$SUDO mkdir -p "$CFG/functions/rndis.usb0"
$SUDO sh -c "echo 02:00:00:00:00:02 > $CFG/functions/rndis.usb0/dev_addr"
$SUDO sh -c "printf '%s' 'MSFT100' > $CFG/functions/rndis.usb0/os_desc/interface.rndis/compatible_id" 2>/dev/null || true
$SUDO mkdir -p "$CFG/functions/ecm.usb0"
$SUDO sh -c "echo 02:00:00:00:00:02 > $CFG/functions/ecm.usb0/dev_addr"
$SUDO ln -sf "$CFG/functions/rndis.usb0" "$CFG/configs/c.1/"
$SUDO ln -sf "$CFG/functions/ecm.usb0"   "$CFG/configs/c.1/"
set +e

if ! $SUDO sh -c "echo $UDC > $CFG/UDC"; then
  say "FAILED: cannot bind the gadget to $UDC"
  sleep 6; exit 1
fi
say "gadget bound to $UDC"

IF=""
for i in $(seq 1 20); do
  for d in /sys/class/net/*; do
    n=$(basename "$d")
    case "$n" in lo|eth0|wlan*|sit*|ip6*) continue ;; esac
    IF=$n; break
  done
  [ -n "$IF" ] && break
  sleep 0.5
done
if [ -z "$IF" ]; then
  say "FAILED: the gadget bound but no interface appeared"
  dmesg | tail -5; sleep 6; exit 1
fi
say "interface=$IF"

$SUDO ip link set "$IF" down
$SUDO ip addr flush dev "$IF"
$SUDO ip addr add 192.168.7.1/24 dev "$IF"
$SUDO ip link set "$IF" up
say "192.168.7.1/24 on $IF"

# A DHCP server is what makes the PC configure itself; without one Windows
# falls back to 169.254.x and the static 192.168.7.2 is the manual step.
if command -v dnsmasq >/dev/null 2>&1; then
  $SUDO pkill -f "dnsmasq.*$IF" 2>/dev/null
  $SUDO setsid dnsmasq --interface="$IF" --bind-interfaces --port=0 \
        --dhcp-range=192.168.7.50,192.168.7.99,12h --dhcp-option=3 \
        --dhcp-option=6 --no-daemon >/dev/null 2>&1 &
  say "dhcp server on $IF (192.168.7.50-99)"
else
  say "no dnsmasq: set 192.168.7.2/24 on the PC by hand"
fi

systemctl is-active --quiet ssh || { $SUDO systemctl start ssh 2>/dev/null; say "started ssh"; }
say "ssh: $(systemctl is-active ssh 2>/dev/null)"

say "READY -- ssh ark@192.168.7.1   (password ark)"
say "== done"
sleep 4
exit 0
