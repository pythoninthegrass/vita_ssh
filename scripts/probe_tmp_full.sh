#!/usr/bin/env bash
# Measures how much a person can actually write to /tmp on a device, by writing
# until the Vita refuses. AC6 and AC7 of TASK-019.01.
#
# Usage: scripts/probe_tmp_full.sh user@host [step-source]
#
#   step-source  a file already on the device appended one copy at a time
#                (default /ux0/data/ssh_server_vita.vpk, ~1.9 MB a step)
#
# ur0: tracks what it holds: `df /ur0` followed the usage while the file was there and
# went back to 1.5G free once it was removed, so `rm` clears a full /tmp -- a reboot is
# only needed to check the volatility claim, not to reclaim the space. The taiHEN
# plugins that keep logs on the RAM disk cannot write while it is full, though.
#
#   ssh user@host "reboot now"      # the server resets itself; someone presses its
#                                   # icon afterwards, nothing restarts the app
#
# Everything it writes is /tmp/fill.bin, which `rm` removes and a reboot clears. The
# numbers it prints are the ones AGENTS.md records, with the date of the run.
set -u
export PATH="/usr/bin:/bin:/usr/sbin:/sbin:$PATH"   # Apple's ssh, not brew's

HOST=${1:-}
SRC=${2:-/ux0/data/ssh_server_vita.vpk}
[ -n "$HOST" ] || { sed -n '2,17p' "$0"; exit 2; }
SSH="ssh -o BatchMode=yes -o ConnectTimeout=8 $HOST"

step=$($SSH "stat $SRC" 2>/dev/null | sed -n 's/^ *Size: \([0-9]*\).*/\1/p')
if [ -z "$step" ]; then
  printf 'probe: %s is not on the device to append from\n' "$SRC"
  exit 2
fi
printf 'probing %s by appending %s bytes at a time from %s\n' "/tmp/fill.bin" "$step" "$SRC"

$SSH "rm /tmp/fill.bin" >/dev/null 2>&1
written=0
for i in $(seq 1 200); do
  out=$($SSH "cat $SRC >> /tmp/fill.bin" 2>&1); rc=$?
  err=$(printf '%s\n' "$out" | grep -v 'closed by remote host')
  if [ -n "$err" ]; then
    printf 'refused at append %d: %s\n' "$i" "$err"
    break
  fi
  if [ "$rc" -ne 0 ]; then
    printf 'append %d failed with status %d and no message\n' "$i" "$rc"
    break
  fi
  written=$((written + step))
  printf '  %-4d %s bytes\n' "$i" "$written"
done

printf '\nlast size the server reports for the file:\n'
$SSH "stat /tmp/fill.bin" 2>&1 | grep -v 'closed by remote host'
printf '\nthe refusal a person sees when /tmp is full, for a fresh small write:\n'
$SSH "echo x > /tmp/one-more.txt" 2>&1 | grep -v 'closed by remote host'
printf '\nand for an sftp upload to the same full directory:\n'
printf 'put /etc/hosts /tmp/sftp-when-full.txt\nbye\n' |
  sftp -q -b - "$HOST" 2>&1 | grep -v 'closed by remote host'
printf '\nthe shell still answers, which is the other half of AC6:\n'
$SSH "pwd" 2>&1 | grep -v 'closed by remote host'
$SSH "ls /ux0/data" 2>&1 | grep -v 'closed by remote host' | head -3
printf '\nwhat is on the RAM disk now:\n'
$SSH "ls -l /tmp" 2>&1 | grep -v 'closed by remote host'
printf '\nreboot the device to clear it: ssh %s "reboot now"\n' "$HOST"
