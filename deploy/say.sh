#!/usr/bin/env bash
# SAY1: a line of the server in the chat of every online room that is not racing. deploy/say.sh <ssh host> "The game has been updated. ..."
# English, 120 characters at most. It says how many players it went to.
set -euo pipefail
[ $# = 2 ] || { echo "usage: $0 <ssh host> \"<text>\"" >&2; exit 1; }
printf '%s' "$2" | ssh -o BatchMode=yes "$1" 'curl -s -m 5 --data-binary @- http://127.0.0.1:9450/say'; echo
