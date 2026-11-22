#!/usr/bin/env bash
# AC7 measurement for the /tmp RAM store: four concurrent exec sessions each copy
# about a megabyte into and back out of /tmp, while a fresh connection is timed to
# its first prompt and df /tmp is sampled at peak.
#
# One-shot probe, run from a workstation against a device running the server:
#   scripts/probe_tmp_load.sh <user>@<vita-ip>
# It leaves /tmp empty and removes its own device files.
set -u
HOST=${1:-}
[ -n "$HOST" ] || { echo "usage: $0 <user@vita>" >&2; exit 2; }

SSH=(/usr/bin/ssh -o BatchMode=yes -o ConnectTimeout=10 "$HOST")
SRC=/ux0/data/probe-1m.bin
N=4
SIZE=1048576
now_ms() { python3 -c 'import time; print(int(time.time()*1000))'; }
# The server has no checksum builtin, so content is verified by pulling each file
# over ssh and hashing it here.
dev_sha() { "${SSH[@]}" "cat \"$1\"" 2>/dev/null | sha256sum | cut -d' ' -f1; }

"${SSH[@]}" "rm -f /tmp/probe-*.bin" 2>/dev/null
"${SSH[@]}" "head -c $SIZE /ux0/data/ssh_server_vita.vpk > $SRC" 2>/dev/null
"${SSH[@]}" "ls -l $SRC" 2>/dev/null | grep -v 'closed by remote'
"${SSH[@]}" "df /tmp | tail -n 1" 2>/dev/null | grep -v 'closed by remote'

say() { printf '%s\n' "$*"; }

say "launching $N concurrent in/out copies of $SIZE bytes"
PIDS=()
for i in $(seq 1 $N); do
  (
    S=$(now_ms)
    OUT=$("${SSH[@]}" "cp $SRC /tmp/probe-$i.bin && cp /tmp/probe-$i.bin /ux0/data/probe-back-$i.bin && echo copied" 2>&1 \
            | grep -v 'closed by remote')
    printf 'session %d (%d ms):\n%s\n' "$i" "$(( $(now_ms) - S ))" "$OUT" > "/var/tmp/tmp-load-$i.txt"
  ) &
  PIDS+=($!)
done

sleep 6
say "df /tmp while they run:"
"${SSH[@]}" "df /tmp" 2>/dev/null | grep -v 'closed by remote'

say "fresh connection to its first prompt, while they run:"
for t in 1 2 3; do
  T0=$(now_ms)
  OUT=$("${SSH[@]}" "echo ready" 2>&1 | grep -v 'closed by remote')
  T1=$(now_ms)
  printf '  attempt %d: %s ms (%s)\n' "$t" "$(( T1 - T0 ))" "$(printf '%s' "$OUT" | tr '\n' ' ')"
done

for p in "${PIDS[@]}"; do wait "$p"; done
say "sessions finished:"
for i in $(seq 1 $N); do cat "/var/tmp/tmp-load-$i.txt"; done

say "df /tmp after:"
"${SSH[@]}" "df /tmp | tail -n 1" 2>/dev/null | grep -v 'closed by remote'

say "content, hashed on this machine after pulling each file over ssh:"
SRC_SHA=$(dev_sha "$SRC")
printf '  source  %s\n' "$SRC_SHA"
ALL_OK=1
for i in $(seq 1 $N); do
  A=$(dev_sha "/tmp/probe-$i.bin")
  B=$(dev_sha "/ux0/data/probe-back-$i.bin")
  if [ "$A" = "$SRC_SHA" ] && [ "$B" = "$SRC_SHA" ]; then V=identical; else V=DIFFER; ALL_OK=0; fi
  printf '  session %d: /tmp %s / back %s -> %s\n' "$i" "${A:0:12}" "${B:0:12}" "$V"
done
[ "$ALL_OK" = 1 ] && say "all four copies match the source through /tmp and back" \
                  || say "MISMATCH: a copy differs from the source"

say "cleaning up"
"${SSH[@]}" "rm -f /tmp/probe-*.bin $SRC /ux0/data/probe-back-*.bin" 2>/dev/null
"${SSH[@]}" "df /tmp | tail -n 1" 2>/dev/null | grep -v 'closed by remote'
say "device files left behind:"
"${SSH[@]}" "ls /ux0/data" 2>/dev/null | grep -v 'closed by remote' | tr -s ' \n' '  '; echo
say "/ur0/tmp:"
"${SSH[@]}" "ls /ur0/tmp" 2>/dev/null | grep -v 'closed by remote'
