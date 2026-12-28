#!/bin/sh
# SPDX-License-Identifier: Zlib
# Usage: open_document.sh ZATHURA PLUGIN_DIR DOCUMENT DATA_DIR

LOG="$4/log"
mkdir -p "$4"

"$1" -l debug -c "$4" -d "$4" -p "$2" "$3" > "$LOG" 2>&1 &

# zathura prints this message only after the plugin has opened the document
RET=1
for i in $(seq 20); do
  grep -q "checking file info" "$LOG" && RET=0 && break
  sleep 0.5
done

# skip the test if zathura uses an installed plugin instead
grep -q "already registered: application/pdf" "$LOG" && RET=77

kill $!
wait $!
cat "$LOG"
exit $RET
