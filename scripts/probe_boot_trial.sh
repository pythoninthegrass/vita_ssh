#!/usr/bin/env bash
# TASK-043: one bounded trial of "does the SSH listener answer after a reboot".
#
# Usage:
#   scripts/probe_boot_trial.sh <ip> [TRIALS]      (TRIALS defaults to 1)
#   TRIAL_DIR=/var/tmp/t043 scripts/probe_boot_trial.sh <vita-ip> 3
#
# The address is the Vita's SSH endpoint, which lives in the gitignored
# CLAUDE.local.md rather than in this file.
#
# Each trial does the same thing, in this order, and writes everything it sees to
# $TRIAL_DIR/trial-<n>-<stamp>/:
#
#   1. pulls sshd.log and sshd.log.old off the card, and lists the crash reports, so
#      the chronology of THIS trial survives the rotation (one generation is all the
#      server keeps: see log_rotate() in src/sshd_hostkey.c)
#   2. runs the client sequence that was in flight when the listener was lost on
#      2026-11-21: an exec, a walk, an sftp get and put, an scp, and the paramiko
#      probe that covers what the stock clients cannot reach
#   3. asks the server to reboot, then polls port 22 four times a second until a
#      banner answers, recording when TCP refused, when it connected, when the banner
#      arrived and when a real login worked -- those four are different failures and
#      only the last one means the server is up
#   4. pulls the logs again, so a file now covers the reboot, and reports the counts
#
# Step 3 needs a person. Nothing relaunches the app after scePowerRequestColdReset(),
# so someone has to press the vitasshd icon once the LiveArea is up. The trial times
# that wait separately from the server's own time to bind: "took 90 s to answer" and
# "took 90 s to answer once it was running" are different findings. Press the icon as
# soon as the LiveArea appears; the reboot request's own instant is printed, so the
# gap from that line to the first "TCP refused" is the human's part of the measurement.
#
# Env:
#   TRIAL_DIR=/var/tmp/t043   where trial directories go
#   USER_NAME=any             the account to ssh as
#   POST_BOOT_S=300           how long to wait for someone to press the icon
#   SEQUENCE=yes|no           run the client sequence (default yes)
#   NO_REBOOT=1               everything except the reboot, to check the harness itself
set -u

export PATH="/usr/bin:/bin:/usr/sbin:/sbin:$PATH"

IP=${1:-}
TRIALS=${2:-1}
[ -n "$IP" ] || { sed -n '2,35p' "$0"; exit 2; }

TRIAL_DIR=${TRIAL_DIR:-/var/tmp/t043}
USER_NAME=${USER_NAME:-any}
POST_BOOT_S=${POST_BOOT_S:-300}
SEQUENCE=${SEQUENCE:-yes}
TARGET="$USER_NAME@$IP"
# The ServerAlive pair bounds a command that never returns, which is what a reboot
# scheduled mid-exec could otherwise leave behind: one probe every 5 s, two misses.
SSH_OPTS=(-o BatchMode=yes -o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new
  -o ServerAliveInterval=5 -o ServerAliveCountMax=2)
mkdir -p "$TRIAL_DIR"

say() { printf '%s %s\n' "$(date '+%H:%M:%S')" "$*"; }

# One command on the Vita, with its stderr kept: the client's "Connection refused" is
# as much of the finding as anything the server says. The one word is the remote
# command line, so expanding it here is the point.
# shellcheck disable=SC2029
dev() { ssh "${SSH_OPTS[@]}" "$TARGET" "$*" 2>&1; }

# The states of port 22, at 250 ms. nc is silent about why -z failed, so the verdict
# comes from -v's stderr: a refusal means nothing is bound, a timeout means the link.
tcp_state() {
  local err
  err=$(/usr/bin/nc -vz -w 1 "$IP" 22 2>&1) && { echo open; return; }
  case "$err" in
  *[Rr]efused*) echo refused ;;
  *timed\ out* | *Timeout*) echo timeout ;;
  *) echo other ;;
  esac
}

newest_dump() {
  sed -nE 's/psp2core-([0-9]+)-.*/\1/p' "$1" | sort -n | tail -1 |
    while read -r epoch; do date -r "$epoch" '+%Y-%m-%d %H:%M:%S'; done
}

# The card's log, off the card. sftp first, not `cat` over exec: measured on the home
# Vita 2026-11-22, 5 of 25 `ssh host cat FILE` pulls of a 746,560-byte log came back short
# (737,280 twice, 741,376, 483,328 and 208,896 bytes, rc 255) while the server logged
# `stopped reading for 30 s; dropping the session` and `transport closed while output
# waited for room` - its WINDOW_STALL_S guard firing on a stalled RF link, which is the
# designed outcome for a session that stops reading. The same runs moved 2 MB by sftp
# without a failure, because sftp paces itself in drain_out() instead of waiting on a
# channel window. `cat` stays as the fallback so a broken sftp subsystem still leaves a
# chronology, and no keepalive options are passed either way: a slow transfer must not be
# mistaken for a dead session.
pull_one() {
  local remote=$1 local_path=$2 mode=$3 try want got
  # Not dev(): it keeps stderr, and the client's "Connection to <vita> closed by
  # remote host." on stderr is digits too, which is how one probe compared against an
  # "expected size" of 074656006440020261122115611.
  want=$(ssh -o BatchMode=yes -o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new \
    "$TARGET" "wc -c < $remote" 2>/dev/null | head -1 | tr -dc '0-9')
  for try in 1 2 3; do
    if printf 'get %s %s\nquit\n' "$remote" "$local_path" |
      /usr/bin/sftp -b - -o BatchMode=yes -o ConnectTimeout=10 \
        -o StrictHostKeyChecking=accept-new "$TARGET" >"$local_path.err" 2>&1 &&
      [ -s "$local_path" ]; then
      rm -f "$local_path.err"
    elif ssh -o BatchMode=yes -o ConnectTimeout=10 -o StrictHostKeyChecking=accept-new \
      "$TARGET" "cat $remote" >"$local_path" 2>"$local_path.err"; then
      rm -f "$local_path.err"
    else
      printf 'pull of %s failed (try %d): %s\n' "$remote" "$try" "$(tr -d '\n' <"$local_path.err")"
      continue
    fi
    # The failure being guarded is a pull that comes back short with no error of its own,
    # so the byte count is the verdict and not the exit status. The live log is still
    # being written, so it can only be asked for at least what it held when measured;
    # a rotated one never changes and must match exactly.
    got=$(wc -c <"$local_path" | tr -dc '0-9')
    if [ -z "$want" ]; then
      [ -n "$got" ] && return 0
    elif [ "$mode" = atleast ]; then
      [ "${got:-0}" -ge "$want" ] && return 0
    elif [ "$got" = "$want" ]; then
      return 0
    fi
    printf 'pull of %s came back %s of %s bytes (try %d)\n' "$remote" "${got:-0}" "$want" "$try"
  done
  rm -f "$local_path" "$local_path.err"
  return 1
}

pull_logs() {
  local dir=$1 suffix mode
  for suffix in '' '.old'; do
    mode=atleast
    [ -n "$suffix" ] && mode=exact
    if pull_one "/ux0/data/vitasshd/sshd.log$suffix" "$dir/sshd.log$suffix" "$mode"; then
      printf 'pulled sshd.log%s: %s lines, last: %s\n' "$suffix" \
        "$(wc -l <"$dir/sshd.log$suffix" | tr -d ' ')" "$(tail -1 "$dir/sshd.log$suffix")"
    else
      printf 'could not pull sshd.log%s\n' "$suffix"
    fi
  done
  dev 'ls /ux0/data' | sed -nE 's/.*(psp2core-[^ ]*).*/\1/p' >"$dir/dumps.txt"
  printf 'crash reports on the card: %s, newest %s\n' \
    "$(wc -l <"$dir/dumps.txt" | tr -d ' ')" "$(newest_dump "$dir/dumps.txt")"
  # The chronology the trial exists to capture, dated from the log's own two clocks:
  # one line per app session with the kernel-boot window its uptime fields allow.
  # Oldest first, because the control compares each session with the one before it and a
  # reset can be logged in the generation that the rotation is about to destroy.
  local -a logs=()
  [ -s "$dir/sshd.log.old" ] && logs+=("$dir/sshd.log.old")
  [ -s "$dir/sshd.log" ] && logs+=("$dir/sshd.log")
  if [ ${#logs[@]} -gt 0 ]; then
    (cd "$(dirname "$0")/.." && uv run --quiet scripts/log_boot_windows.py --check "${logs[@]}") \
      >"$dir/boot-windows.txt" 2>&1
    printf 'boot windows: %s (see boot-windows.txt); %s\n' \
      "$(grep -c '^session ' "$dir/boot-windows.txt" | tr -d ' ')" \
      "$(grep -o 'boot [0-9:]*\.\.[0-9:]*' "$dir/boot-windows.txt" | head -1)"
  fi
}

# What was in flight at 19:36 on 2026-11-21, in that shape: one-shots and transfers.
run_sequence() {
  local dir=$1
  {
    say 'sequence: exec pwd'
    dev 'pwd'
    say 'sequence: exec du of a bounded tree'
    dev 'du /ux0/data/vitasshd'
    say 'sequence: sftp get'
    printf 'get /ux0/data/vitasshd/sshd.log %s/sftp-get.bin\nquit\n' "$dir" |
      /usr/bin/sftp -b - -o BatchMode=yes -o ConnectTimeout=10 "$TARGET" 2>&1 | tail -4
    say 'sequence: sftp put of 2 MB'
    head -c 2000000 /dev/urandom >"$dir/put.bin"
    printf 'put %s/put.bin /ux0/data/t043-put.bin\nquit\n' "$dir" |
      /usr/bin/sftp -b - -o BatchMode=yes -o ConnectTimeout=10 "$TARGET" 2>&1 | tail -4
    say 'sequence: scp of the same 2 MB'
    /usr/bin/scp -q -o BatchMode=yes -o ConnectTimeout=10 "$dir/put.bin" \
      "$TARGET:/ux0/data/t043-scp.bin" 2>&1 | tail -3
    say 'sequence: the paramiko probe'
    if command -v uv >/dev/null 2>&1; then
      (cd "$(dirname "$0")/.." && uv run --quiet scripts/sftp_probe.py "$TARGET" 2>&1 | tail -8)
      # A python connect is refused outright by a sandboxed shell, so the probe can
      # report "Unable to connect to port 22" while the server is plainly fine, which
      # is no finding at all. nc at the same instant tells the two apart: if it
      # connects, the probe's failure is where it ran, not what it ran against.
      if [ "$(tcp_state)" = open ]; then
        echo '  (nc connects at the same instant: any connect failure above is this shell, not the server)'
      else
        echo '  (nc also fails: the port really is down at this instant)'
      fi
    else
      echo 'uv not found, skipping the paramiko probe'
    fi
    say 'sequence: /tmp through the same session'
    dev 'cp /ux0/data/t043-scp.bin /tmp/a.bin ; df /tmp ; rm /tmp/a.bin'
    say 'sequence: removing what it left'
    dev 'rm /ux0/data/t043-put.bin ; rm /ux0/data/t043-scp.bin'
  } 2>&1 | tee "$dir/sequence.txt"
}

# Poll until a command runs again. Two phases, and the reason they are separate is the
# server's own limit: every connection the app accepts takes one of four slots until
# the handshake times out at 30 s (TASK-012), so a watch that fired an nc and an ssh
# at each turn evicted its own login attempt -- the dry run polled 251 times over 300 s
# and never got one through. Phase A is the cheap nc -z, only while nothing is bound
# (there the kernel answers, so the app never sees it). Phase B is one ssh per turn and
# no nc at all, which is also exactly what the user does.
wait_for_listener() {
  local dir=$1 deadline out
  local seen_down='' seen_refused='' seen_open='' seen_stalled='' seen_login='' polls_a=0 polls_b=0
  local -a poll_opts=(-o BatchMode=yes -o ConnectTimeout=2 -o StrictHostKeyChecking=accept-new)
  # Offsets are seconds since the reboot was asked for, not since the script started:
  # the pre-flight sequence takes a minute and a half, and a report of "+489 s" for a
  # 4 s boot is useless.
  deadline=$((REBOOT_T0 + POST_BOOT_S))

  # Phase 0: the server is still up when this is called, and the reset takes several
  # seconds to land. Recording the moment the port actually went away is what makes
  # the later "first open" mean "came back" and not "was never gone".
  if [ "${NO_REBOOT:-0}" != 1 ]; then
    while [ "$SECONDS" -lt "$deadline" ] && [ -z "$seen_down" ]; do
      [ "$(tcp_state)" = refused ] && seen_down=$((SECONDS - REBOOT_T0))
      sleep 0.25
    done
    [ -n "$seen_down" ] && say "watch: the port went away - the reset landed"
  fi

  while [ "$SECONDS" -lt "$deadline" ] && [ -z "$seen_open" ]; do
    polls_a=$((polls_a + 1))
    case "$(tcp_state)" in
    refused)
      [ -n "$seen_refused" ] || {
        seen_refused=$((SECONDS - REBOOT_T0))
        say 'watch: TCP refused - nothing is bound to 22'
      }
      ;;
    open)
      seen_open=$((SECONDS - REBOOT_T0))
      say 'watch: TCP connects - something is bound to 22, switching to ssh only'
      ;;
    esac
    sleep 0.25
  done

  while [ "$SECONDS" -lt "$deadline" ]; do
    polls_b=$((polls_b + 1))
    out=$(ssh "${poll_opts[@]}" "$TARGET" 'echo alive' 2>&1 | tail -3 |
      LC_ALL=C tr -cd '\040-\176\n' | tr '\n' '|')
    case "$out" in
    alive*)
      seen_login=$((SECONDS - REBOOT_T0))
      say 'watch: a real login ran a command'
      break
      ;;
    *'[Cc]onnection refused'*)
      [ -n "$seen_refused" ] || {
        seen_refused=$((SECONDS - REBOOT_T0))
        say 'watch: ssh says connection refused - nothing is bound to 22'
      }
      ;;
    *'banner exchange'* | *'SSH protocol banner'*)
      [ -n "$seen_stalled" ] || {
        seen_stalled=$((SECONDS - REBOOT_T0))
        say 'watch: ssh connects and gets no banner - bound but not serving'
      }
      ;;
    esac
    sleep 0.5
  done
  {
    printf 'watch: %d polls before the port opened, %d ssh attempts after it\n' \
      "$polls_a" "$polls_b"
    printf 'watch: down at +%s s, first refused at +%s s, first open at +%s s, first no-banner at +%s s, first login at +%s s\n' \
      "${seen_down:--}" "${seen_refused:--}" "${seen_open:--}" "${seen_stalled:--}" "${seen_login:--}"
    [ -n "$seen_login" ] || printf 'watch: NO LOGIN within %s s, last ssh said: %s\n' \
      "$POST_BOOT_S" "${out:-none}"
  } | tee -a "$dir/boot-watch.txt"
}

# What the server's own log says about the boot the trial just caused: when the process
# started, when it bound, when it first accepted. That is what separates the wait for a
# person to press the icon from the time the server took to come up.
boot_lines() {
  local dir=$1
  # Everything after the LAST boot marker: the after-log holds every boot since the
  # 256 KB rotation, and the one this trial caused is the last of them.
  awk '/=== VitaSSHd starting/ {keep = 1; buf = ""} keep {buf = buf $0 ORS}
       END {printf "%s", buf}' "$dir/after/sshd.log" 2>/dev/null |
    grep -E 'VitaSSHd starting|/tmp:|trying port|poll loop starting|ready: ssh|watching listener|incoming: fd|key exchange complete|accept failed|listener:|address changed|loop stalled|server thread' |
    head -20
}

for trial in $(seq "$TRIALS"); do
  dir="$TRIAL_DIR/trial-$trial-$(date +%Y%m%d-%H%M%S)"
  mkdir -p "$dir"
  say "=== trial $trial in $dir"

  # ssh prints "Connection to <host> closed by remote host." on stderr for every exec,
  # because the server closes the transport once the command is done, so the verdict is
  # the command's own stdout with stderr dropped, not the last line of everything.
  if [ "$(ssh "${SSH_OPTS[@]}" "$TARGET" 'echo alive' 2>/dev/null)" != alive ]; then
    say "trial $trial aborted: no working command from $IP before the reboot, so the trial is invalid"
    continue
  fi

  say 'pre-flight: pulling the logs'
  pull_logs "$dir" | tee "$dir/pre-log.txt"

  if [ "$SEQUENCE" = yes ]; then
    say 'pre-flight: running the client sequence'
    run_sequence "$dir" >/dev/null
  fi

  say 'rebooting the device (press the vitasshd icon when the LiveArea appears)'
  : >"$dir/boot-watch.txt"
  REBOOT_T0=$SECONDS
  if [ "${NO_REBOOT:-0}" = 1 ]; then
    # Lets the harness itself be checked end to end without costing a boot.
    say 'NO_REBOOT=1: skipping the reboot and watching the running server instead'
  else
    say "reboot requested at $(date '+%Y-%m-%d %H:%M:%S')"
    dev 'reboot now' >"$dir/reboot.txt" 2>&1
    say "reboot command returned at $(date '+%Y-%m-%d %H:%M:%S'): $(tail -1 "$dir/reboot.txt")"
  fi
  wait_for_listener "$dir"

  say 'post-boot: pulling the logs again'
  mkdir -p "$dir/after"
  pull_logs "$dir/after" | tee "$dir/post-log.txt"
  say "what the server logged about this boot"
  boot_lines "$dir" | sed 's/^/    /' | tee -a "$dir/boot-lines.txt"
  say "trial $trial done; artifacts in $dir"
done
