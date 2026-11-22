#!/usr/bin/env bash
# TASK-043: say which of the three failure states the server is in, from the workstation.
#
# Usage:
#   scripts/probe_listener_state.sh [MODE] <ip> [port]     (MODE defaults to once, port to 22)
#
#   MODE once   one snapshot, one line (the cheap checks plus, with DEEP=1, the ones over ssh)
#   MODE watch  snapshot every INTERVAL seconds and print only where the state changes
#
# The three states a report of "port 22 refused while the Vita pings" can mean, and
# what each one costs, are different, so the probe keeps them apart instead of
# reporting "unreachable":
#
#   healthy      the banner arrives -> the listener and the poll loop both run
#   no-listener  TCP refused (RST) -> nothing is bound to the port: the process has
#                exited (a vpk install handoff does this on purpose for ~10 s) or the
#                listener was closed and not yet rebuilt
#   no-loop      TCP connects, no banner in BANNER_S -> a socket is bound but the poll
#                loop is not running: the app is suspended, or the loop is stalled
#                (sshd.log says "poll: loop stalled for N ms" when it comes back)
#   timeout      TCP connect times out with ping answering -> the link, not the app
#   down         ping itself is silent
#
# Two cross-checks that cost nothing and settle most questions: the Wi-Fi Turbo
# plugin's own listener on 1339 (it is a kernel/user plugin, so it answers whether or
# not our app does, which is how to tell "the network is fine" from "the app is gone")
# and the newest crash report on the memory card, which only DEEP=1 reads because it
# needs ssh and ssh is the thing that may be broken.
#
# Env:
#   INTERVAL=0.25   watch spacing
#   BANNER_S=3      how long to wait for the banner after TCP connects
#   DEEP=1          also read the app's log tail and the crash-report listing over ssh
#   USER_NAME=any   the account to ssh as for the deep checks
#
# A banner check leaves a half-open connection, which costs the server one of its
# four slots until the handshake times out at 30 s (see TASK-012) and logs one
# "handshake failed" line. That is why watch does the banner only when TCP state
# changed, and why a run that only wants to know "is it listening" should use -z.
set -u

export PATH="/usr/bin:/bin:/usr/sbin:/sbin:$PATH"

MODE=${1:-once}
case "$MODE" in once | watch) shift ;; *) MODE=once ;; esac
IP=${1:-}
PORT=${2:-22}
[ -n "$IP" ] || { sed -n '2,12p' "$0"; exit 2; }

INTERVAL=${INTERVAL:-0.25}
BANNER_S=${BANNER_S:-3}
DEEP=${DEEP:-0}
USER_NAME=${USER_NAME:-any}
PLUGIN_PORT=${PLUGIN_PORT:-1339}
SSH_OPTS=(-o BatchMode=yes -o ConnectTimeout=5 -o StrictHostKeyChecking=accept-new)

# TCP connect result, distinguishing a refusal from a timeout: nc is silent about it
# at -z, so the verdict comes from -v's stderr, not from the exit status.
tcp_state() {
  local err
  err=$(/usr/bin/nc -vz -w 2 "$IP" "$1" 2>&1) && { echo open; return; }
  case "$err" in
  *[Rr]efused*) echo refused ;;
  *timed\ out* | *Timeout*) echo timeout ;;
  *) echo "closed:$err" ;;
  esac
}

# One ping is not enough on this link: the first probe after a quiet period is
# routinely dropped, so a single -c 1 reports "no" while ssh works fine at the same
# instant. Three tries is what matches what a user actually experiences.
ping_state() {
  local _try out
  for _try in 1 2 3; do
    out=$(/sbin/ping -c 1 -t 2 "$IP" 2>&1) || continue
    printf '%s' "$out" | grep -q 'bytes from' || continue
    printf '%s' "$out" | sed -nE 's/.*time[=<]([0-9.]+) ms.*/\1/p' | tail -1
    return
  done
  echo no
}

# libssh does not write its version string until it has read the client's, so an nc
# that only reads sees nothing even from a healthy server: 4 of 5 such probes read
# "none" while `ssh ... pwd` worked at the same instant. Sending a client version is
# what makes "no banner" mean "not serving" rather than "etiquette". The server logs
# one "handshake failed" line per probe, which is the cost of this check.
banner_state() {
  local b
  # The read picks up the key-exchange payload behind the version line, and that is
  # binary: cut at the line's own CR first, then drop any stray non-printable byte, so
  # the field is the version and not the two bytes that happened to follow it.
  b=$(printf 'SSH-2.0-ProbeListener_1.0\r\n' |
    nc -w "$BANNER_S" "$IP" "$PORT" 2>/dev/null | head -c 120 |
    cut -d$'\r' -f1 | LC_ALL=C tr -cd '\040-\176')
  [ -n "$b" ] && printf '%s' "$b" || echo none
}

plugin_state() {
  local r
  r=$(printf 'status\n' | nc -w 2 "$IP" "$PLUGIN_PORT" 2>/dev/null | head -1)
  case "$r" in
  *ssid=*) echo "ok($r)" ;;
  '') echo closed ;;
  *) echo "odd($r)" ;;
  esac
}

# The newest crash report's epoch, decoded. The name is the crash time, so this says
# "was there a crash report, and when" without mounting the card.
dumps_state() {
  local newest
  newest=$(ssh "${SSH_OPTS[@]}" "$USER_NAME@$IP" "ls /ux0/data" 2>/dev/null |
    sed -nE 's/.*psp2core-([0-9]+)-.*/\1/p' | sort -n | tail -1)
  [ -n "$newest" ] || { echo "dumps=none-seen"; return; }
  echo "dumps=newest=$(date -r "$newest" '+%Y-%m-%d %H:%M:%S')"
}

log_tail() {
  ssh "${SSH_OPTS[@]}" "$USER_NAME@$IP" \
    "tail -n 1 /ux0/data/vitasshd/sshd.log" 2>/dev/null | tail -1
}

snapshot() {
  local label=${1:-once} cheap=${2:-full} ping tcp banner state
  ping=$(ping_state)
  tcp=$(tcp_state "$PORT")
  case "$tcp" in
  open)
    if [ "$cheap" = cheap ]; then
      banner=- state=listening
    else
      banner=$(banner_state)
      case "$banner" in
      SSH-*) state=healthy ;;
      none) state=no-loop ;;
      *) state=odd-banner ;;
      esac
    fi
    ;;
  refused) banner=- state=no-listener ;;
  timeout) banner=- state=timeout ;;
  *) banner=- state="tcp-$tcp" ;;
  esac
  printf '%s %s ip=%s label=%s state=%s ping=%s tcp%s=%s banner=%s' \
    "$(date '+%Y-%m-%d %H:%M:%S')" "$(date +%s)" "$IP" "$label" "$state" "$ping" \
    "$PORT" "$tcp" "$banner"
  [ "$cheap" = cheap ] || printf ' plugin=%s' "$(plugin_state)"
  [ "$state" = no-listener ] && printf ' note=nothing-bound-check-for-a-handoff'
  [ "$state" = no-loop ] && printf ' note=bound-but-not-serving-check-poll-stalled'
  if [ "$DEEP" = 1 ] && [ "$tcp" = open ]; then
    printf ' %s log=%s' "$(dumps_state)" "$(log_tail)"
  fi
  printf '\n'
}

if [ "$MODE" = once ]; then
  snapshot "${LABEL:-once}"
  exit 0
fi

prev=""
end=$((SECONDS + ${WATCH_S:-300}))
while [ "$SECONDS" -lt "$end" ]; do
  # The cheap poll is ping plus one TCP connect: no banner, so it costs the server
  # no slot and logs nothing. Only a change earns the expensive snapshot.
  line=$(snapshot watch cheap)
  state=$(printf '%s' "$line" | sed -nE 's/.* state=([^ ]*).*/\1/p')
  [ "$state" = "$prev" ] || {
    printf '%s\n' "$line"
    [ "$state" = listening ] || snapshot watch change
    prev="$state"
  }
  sleep "$INTERVAL"
done
printf '%s watch ended after %ss\n' "$(date '+%H:%M:%S')" "$WATCH_S"
