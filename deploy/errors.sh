#!/usr/bin/env bash
# Prints the newest error reports from the VPS; changes nothing there.
#   deploy/errors.sh <ssh host> [how many, 50]
set -euo pipefail
HOST=${1:?usage: deploy/errors.sh <ssh host> [how many]}
N=${2:-50}
[[ "$N" =~ ^[0-9]+$ ]] || { echo "how many: a number"; exit 2; }
ssh "$HOST" "sudo tail -$N /var/lib/nfs5-web/error.log 2>/dev/null || echo '(no error log yet)'"
