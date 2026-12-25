#!/usr/bin/env bash
# Prints the newest bug reports of the PLAY page (web/cloud/reports.mjs) from the VPS; changes nothing there.
#   deploy/reports.sh <ssh host> [how many, 20]
set -euo pipefail
HOST=${1:?usage: deploy/reports.sh <ssh host> [how many]}
N=${2:-20}
[[ "$N" =~ ^[0-9]+$ ]] || { echo "how many: a number"; exit 2; }
ssh "$HOST" "sudo -n node /opt/nfs5-web/web/cloud/reports.mjs /var/lib/nfs5-web/cloud/reports $N"
