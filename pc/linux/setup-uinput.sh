#!/bin/bash
# One-time setup so Slate can create its virtual pen (run once, then log out and back in).
set -e
if [ "$(id -u)" -ne 0 ]; then exec sudo "$0" "$@"; fi
USER_NAME="${SUDO_USER:-$USER}"
echo 'KERNEL=="uinput", SUBSYSTEM=="misc", MODE="0660", GROUP="input", OPTIONS+="static_node=uinput"' > /etc/udev/rules.d/60-slate-uinput.rules
echo uinput > /etc/modules-load.d/slate-uinput.conf
modprobe uinput || true
usermod -aG input "$USER_NAME"
udevadm control --reload-rules && udevadm trigger --name-match=uinput || true
echo "Done. Log out and back in, then start Slate."
