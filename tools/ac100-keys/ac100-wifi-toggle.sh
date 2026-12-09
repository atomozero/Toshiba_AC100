#!/bin/sh
# Copyright 2026, Andrea Bernardi
# SPDX-License-Identifier: MIT
#
# ac100-wifi-toggle
#
# Switches the Wi-Fi off, or on again: the antenna key of the AC100 (F8)
# runs it. Off, the interface stays down until it is switched on again or
# the system starts again; on, net_server joins the network it knows.

wireless=
for device in /dev/net/*/*; do
	info=$(ifconfig "$device" 2>/dev/null) || continue
	case "$info" in
		*"Media type: 802.11"*) wireless="$wireless $device" ;;
	esac
done
[ -n "$wireless" ] || exit 1

# any of them up: all off; else all on
state=on
for device in $wireless; do
	if ifconfig "$device" | grep -q "Metric: [0-9]*, up"; then
		state=off
	fi
done

for device in $wireless; do
	if [ $state = off ]; then
		ifconfig "$device" down
	else
		ifconfig "$device" up
	fi
done

if [ $state = off ]; then
	notify --group Wi-Fi --messageID ac100-wifi --title Wi-Fi "Wi-Fi off"
else
	notify --group Wi-Fi --messageID ac100-wifi --title Wi-Fi \
		"Wi-Fi on: joining the network"
fi
