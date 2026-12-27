#!/usr/bin/env bash
# Prints what players do with the online overlay (web/online/stats.mjs) from the VPS; changes nothing there.
#   deploy/overlay_stats.sh <ssh host> [days, 30]
set -euo pipefail
HOST=${1:?usage: deploy/overlay_stats.sh <ssh host> [days]}
N=${2:-30}
[[ "$N" =~ ^[0-9]+$ ]] || { echo "days: a number"; exit 2; }
ssh "$HOST" "sudo -n node /opt/nfs5-web-online/online/stats.mjs /var/lib/private/nfs5-web-online $N"
