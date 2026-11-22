#!/usr/bin/env -S uv run --script

# /// script
# requires-python = ">=3.13,<3.14"
# dependencies = []
# ///

"""
Dates each app session in a vitasshd log by intersecting the boot window of its lines.

The log prefix is "[%3llu.%03llu]" from sceKernelGetSystemTimeWide()/1000 milliseconds
(sh_console_log in src/sshd.c): the left field is minutes since the kernel booted,
wrapped at 1000, and the right field is the milliseconds within the current second. The
seconds-within-minute digit is never printed, so one line pins its boot only to a 60 s
bucket and the right field does not even order two lines. The wall-clock stamp on the
same line is the precise field; the uptime field is the one that says whether the kernel
restarted, which is the question a "did the device reboot" report turns on.

Each line therefore says: boot in [wall - (L+1)*60, wall - L*60]. A session's lines must
all hold, so its boot window is their intersection. An empty intersection means the
session crossed a boot; two sessions with disjoint windows are two boots. The uptime
clock survives an app relaunch within a boot, so a gap with no "=== VitaSSHd starting"
line is awake-and-idle rather than a restart.

--check runs the positive control: every logged cold reset must be followed by a session
whose window is disjoint from the one before it. A reset that the method cannot see means
the windows are too wide to date a boot at all, and the exit status says so.

Usage:
  uv run scripts/log_boot_windows.py ux0-pulled/sshd.log ux0-pulled/sshd.log.old
  uv run scripts/log_boot_windows.py --check live.log
"""

import re
import sys
from datetime import datetime, timedelta

LINE = re.compile(r"^\[(\d{4}-\d{2}-\d{2} \d{2}:\d{2}:\d{2})\s+(\d+)\.(\d{3})\]\s(.*)$")
START = "=== VitaSSHd starting"
REBOOT = "reboot: issuing scePowerRequestColdReset()"
ENDED = "server thread ended"


def read_sessions(path):
    """Split one log file into app sessions: each a list of (wall, minutes, ms, body)."""
    current, out = [], []
    with open(path, errors="replace") as handle:
        for raw in handle:
            match = LINE.match(raw)
            if not match:
                continue
            wall = datetime.strptime(match.group(1), "%Y-%m-%d %H:%M:%S")
            record = (wall, int(match.group(2)), int(match.group(3)), match.group(4))
            if record[3].startswith(START) and current:
                out.append(current)
                current = []
            current.append(record)
    if current:
        out.append(current)
    return out


def boot_window(lines):
    """The interval of kernel-boot times every line in one session allows."""
    low, high = None, None
    for wall, minutes, _ms, _body in lines:
        start = wall - timedelta(minutes=minutes + 1)
        end = wall - timedelta(minutes=minutes)
        low = start if low is None or start > low else low
        high = end if high is None or end < high else high
    return low, high


def report(sessions, label=""):
    """Print one session per line and check the whole set, which may span log rotations.

    sessions is a list of (path, lines). The set spans files on purpose: a reset logged
    just before the rotation lives in sshd.log.old and the boot it caused is in sshd.log,
    so the control that a reset must move the window only works across the pair.
    """
    ok = True
    prev_low = prev_high = None
    pending_reset = False
    shown = None
    for number, (path, lines) in enumerate(sessions, 1):
        if path != shown:
            print(f"=== {path}")
            shown = path
        low, high = boot_window(lines)
        first, last = lines[0][0], lines[-1][0]
        field_low = min(line[1] for line in lines)
        field_high = max(line[1] for line in lines)
        events = [
            body.split(":")[0]
            for _, _, _, body in lines
            if body.startswith(START) or body.startswith(REBOOT) or body.startswith(ENDED)
        ]
        verdict = "consistent" if low <= high else "CROSSED A BOOT"
        gap = "" if prev_low is None else f"  boot-gap {(low - prev_low).total_seconds():+8.0f} s"
        print(
            f"session {number:2d}  {first} -> {last}  lines {len(lines):5d}  "
            f"uptime-field {field_low}..{field_high}  "
            f"boot {low:%H:%M:%S}..{high:%H:%M:%S} ({(high - low).total_seconds():.0f} s wide)  "
            f"{verdict}{gap}"
        )
        print(f"           events: {', '.join(events) if events else 'none'}")
        if low > high:
            print(f"           {path}: session {number} holds no boot time; it crossed a reset")
            ok = False
        if prev_low is not None:
            shares = low <= prev_high and high >= prev_low
            if pending_reset and shares:
                print(
                    f"           {path}: session {number} follows a logged cold reset but still "
                    f"allows the previous boot; the windows are too wide to date a reset"
                )
                ok = False
            if not pending_reset and not shares:
                reason = "with no reset logged between them"
                print(f"           {path}: session {number} disagrees with the boot before it {reason}")
        prev_low, prev_high = low, high
        pending_reset = any(body.startswith(REBOOT) for _, _, _, body in lines)
    resets_seen = sum(1 for _path, lines in sessions for _, _, _, body in lines if body.startswith(REBOOT))
    if label and resets_seen == 0:
        print(f"{label}: no {REBOOT!r} line, so the reset control did not run")
    return ok, resets_seen


def main(argv):
    check = "--check" in argv
    paths = [a for a in argv if not a.startswith("--")]
    if not paths:
        print(__doc__)
        return 2
    sessions = []
    for path in paths:
        sessions.extend((path, lines) for lines in read_sessions(path))
    ok, resets_seen = report(sessions, "--check" if check else "")
    if check and resets_seen == 0:
        ok = False
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
