#!/usr/bin/env bash
# Prints the newest bug reports of the PLAY page (web/cloud/reports.mjs) from the VPS; changes nothing there.
#   deploy/reports.sh <ssh host> [how many, 20]
#   deploy/reports.sh <ssh host> save <report number> <file.zip>      the save attached to a report
set -euo pipefail
HOST=${1:?usage: deploy/reports.sh <ssh host> [how many]}
if [ "${2:-}" = save ]; then
  ID=${3:?the report number}; OUT=${4:?the file to write}
  [[ "$ID" =~ ^[0-9]{8}-[0-9]{4}-[0-9a-f]{6}$ ]] || { echo "not a report number"; exit 2; }
  [ -e "$OUT" ] && { echo "$OUT is there already"; exit 2; }
  ssh "$HOST" "sudo -n cat /var/lib/nfs5-web/cloud/reports/$ID.zip" > "$OUT" || { rm -f "$OUT"; exit 1; }
  echo "$OUT: $(wc -c < "$OUT") bytes"; exit 0
fi
N=${2:-20}
[[ "$N" =~ ^[0-9]+$ ]] || { echo "how many: a number"; exit 2; }
ssh "$HOST" "sudo -n node /opt/nfs5-web/web/cloud/reports.mjs /var/lib/nfs5-web/cloud/reports $N"
