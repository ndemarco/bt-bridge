#!/usr/bin/env bash
# btb.sh — Linux companion for bt-bridge. See bt-bridge spec §8.
#
# Auto-detects the bt-bridge CDC port and forwards `btb <args>` to it.
# Usage examples:
#   ./btb.sh list
#   ./btb.sh pair
#   ./btb.sh remove 0
#   ./btb.sh bootmode simple
#   ./btb.sh clearall

set -e

PORT=$(ls /dev/serial/by-id/*bt-bridge* 2>/dev/null | head -1)
[ -z "$PORT" ] && PORT=$(ls /dev/ttyACM* 2>/dev/null | head -1)

if [ -z "$PORT" ]; then
    echo 'bt-bridge CDC port not found. Is the device plugged in (Rich mode)?' >&2
    exit 1
fi

stty -F "$PORT" 115200 raw -echo
exec 3<>"$PORT"
printf 'btb %s\r\n' "$*" >&3
timeout 2 cat <&3
