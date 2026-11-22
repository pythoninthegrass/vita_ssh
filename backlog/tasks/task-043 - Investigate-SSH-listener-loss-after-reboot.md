---
id: TASK-043
title: Investigate SSH listener loss after reboot
status: Done
assignee: []
created_date: '2026-11-22T06:14:00Z'
updated_date: '2026-11-22T21:22:00Z'
labels:
  - network
  - device
dependencies: []
references:
  - src/sshd.c
  - src/sshd_hostkey.c
  - scripts/smoke.sh
  - scripts/abandon_probes.sh
  - scripts/probe_listener_state.sh
  - scripts/probe_boot_trial.sh
  - scripts/parse_dump.py
  - docs/turbo-wifi.md
  - scripts/log_boot_windows.py
  - >-
    backlog/tasks/task-044 -
    Log-a-periodic-liveness-line-from-the-server-poll-loop.md
  - >-
    backlog/tasks/task-045 -
    Notice-a-dead-listener-without-waiting-for-an-accept-attempt.md
  - >-
    backlog/tasks/task-046 -
    Free-a-session-slot-held-by-a-client-that-vanished-without-closing.md
priority: medium
type: bug
ordinal: 81000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
On 2026-11-21 the home Vita answered SSH after reboot. The next SFTP smoke connection closed, and TCP port 22 then refused connections while the Vita still answered ping. After manual app relaunch, SFTP pwd, real-directory listing, and short and long synthetic-root listings passed, with an independent SSH command after each. No new dump was visible in the initial listing. The event is not attributed to SFTP, the scratch implementation, or a Wi-Fi plugin; ordinary network-loss recovery is already tracked elsewhere. See TASK-019.01 for the original device observations and CLAUDE.local.md for device context.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [x] #1 Capture and compare post-reboot app, network, and listener state before a client attempt and after any failure; note client outcomes, log chronology, and whether a crash report exists.
- [x] #2 Record a supported cause or a bounded non-reproduction with trial count and remaining unknowns. Distinguish process exit, lost listener, and a connection-only failure; do not infer cause from timing.
- [x] #3 No defect was isolated: record what the surviving evidence covers, the state it cannot exclude, and the verification a fix would need, and hand each surviving state to its own task. Do not depend on or block the RAM-backed /tmp work absent evidence linking it.
<!-- AC:END -->

## Implementation Plan

<!-- SECTION:PLAN:BEGIN -->
Date each app session in the surviving device log by intersecting the boot window every line implies, and check that method against the resets the same card logged, so "no reboot" is a measurement rather than an impression. Then run bounded reboot trials with `scripts/probe_boot_trial.sh`, each of which needs the icon pressed by hand, and compare the client's view of port 22 with the server's own lines at the same instant. Keep the session-cap state, which reproduces on demand, apart from the reported state.
<!-- SECTION:PLAN:END -->

## Implementation Notes

<!-- SECTION:NOTES:BEGIN -->
### What the log's uptime field can and cannot date

`sh_console_log()` in src/sshd.c prints `[%3llu.%03llu]` from `sceKernelGetSystemTimeWide() / 1000` milliseconds as `(now / 60000) % 1000` and `now % 1000`. The left field is minutes since the kernel booted, wrapped at 1000; the right field is the milliseconds **within the current second**. The seconds-within-minute digit is never printed, so:

- one line dates its boot only to a 60 s bucket, and its right field says nothing about which second;
- the right field does not order two lines: `[0.100]` at 5.1 s and `[0.050]` at 61.05 s are in order, but `[0.100]` at 5.1 s and `[0.050]` at 7.05 s are not;
- the wall-clock stamp on the same line is the only precise field, and the uptime field's job is the coarse one: whether the kernel restarted.

Two earlier readings of this field are void: it is not seconds (which invented a clock anomaly), and `0.927` is not "0.927 s of uptime" (it is any time in the first minute ending in 927 ms). Both errors came from treating the printed pair as a fixed-point number.

The wall-clock field is the device's RTC, which matched this workstation's local clock (UTC-6) to the minute throughout, so every absolute time quoted here is device-local, not UTC.

### What the surviving record covers

- `ux0:/data/vitasshd/sshd.log.old`: 509,624 bytes, 7,121 lines, 2026-11-21 17:25:39 to 2026-11-22 00:15:10.
- `ux0:/data/vitasshd/sshd.log`: 689,573 bytes, 9,707 lines, 00:15:17 to 01:39:24 as pulled.
- `log_rotate()` in src/sshd_hostkey.c compares the file against `LOG_MAX_BYTES` (256 KiB) only at `sh_log_open()` and keeps one generation. Between opens every start appends to the same file, so this record is continuous from 17:25:39 onward and everything the app logged earlier on 11-21 was destroyed by the rotation at 00:15.
- 19:36 on 11-21 is inside the surviving record: between 17:28:49 (`session <peer> closed: exec command done`) and 23:37:27 (`incoming: fd 4, events 0x1; accepting`) the file holds no lines at all.

### Dating a boot: intersect every line's window, then check the method on a known reset

Each line says the kernel booted in `[wall - (minutes+1)*60 - 2s, wall - minutes*60 + 2s]`: the field is `floor(uptime_seconds/60)`, so the seconds inside the minute are unknown, and the two clocks in one line are read by separate `sceRtc` and `sceKernelGetSystemTimeWide` calls that sit about a second apart (visible as one wall second carrying two minute values, always at the second of the minute the boot landed in). A session's lines must all hold, so its boot window is their intersection; an empty intersection means the session crossed a boot, and two sessions with disjoint windows are two boots. `scripts/log_boot_windows.py` computes this and its `--check` runs the control below. Applied to the surviving logs:

| session | first line | last line | lines | uptime field | boot window |
| --- | --- | --- | --- | --- | --- |
| old/1 | 11-21 17:25:39 | 11-21 23:38:10 | 569 | 1..374 | 17:23:38..17:23:42 |
| old/2 | 11-21 23:38:18 | 11-21 23:42:18 | 144 | 374..378 | 17:23:34..17:23:47 |
| old/3 | 11-21 23:42:26 | 11-22 00:15:10 | 6,408 | 378..411 | 17:23:38..17:23:42 |
| cur/1 | 11-22 00:15:17 | 11-22 00:15:55 | 102 | 411..412 | 17:23:25..17:23:47 |
| cur/2 | 11-22 00:16:03 | 11-22 00:33:04 | 2,229 | 412..429 | 17:23:38..17:23:42 |
| cur/3 | 11-22 00:33:12 | 11-22 00:58:59 | 892 | 429..455 | 17:23:38..17:23:43 |

The kernel booted between **17:23:38 and 17:23:42 on 2026-11-21**, and no session disagrees. The method was then checked against the resets the same card logged on 11-22: `reboot: issuing scePowerRequestColdReset()` at 00:58:59 is followed by a session whose window is 00:59:02..00:59:06, 27,324 s after the boot every earlier session allowed, and the next reset at 01:00:19 by a session at 01:00:22..01:00:26. A real cold reset moves the window by hours and drops the uptime field to 0, so the method sees one; the two checks in the script are exactly those two movements.

### What the record rules out for 19:36, and the one state it cannot

- Device reboot. Session old/1 runs 17:25:39 to 23:38:10 as one session with one start line; the 23:38:10 line sits in minute 374 of the 17:23:38..42 boot. A reset at 19:36 would have left that line in minute 242 instead, and left a second `=== VitaSSHd starting` at ~19:40 the way the 23:38:18 relaunch did.
- Suspend across the silence. Between 17:28:49 (minute 5) and 23:37:27 (minute 373) the kernel clock advanced 368 minutes, 22,080 s, while the wall clock advanced 22,118 s: a 38 s difference against a field that is only accurate to the minute at each end. The system timer stops for a suspend and the wall clock does not, so the device sat awake and idle for those 6 h 09 min.
- Refusal at the session cap. `refused <peer>: 4 sessions already open` is logged by `on_incoming()` whenever the table is full (seen at 01:44:17 and 01:47:17 on 11-22 for other reasons); no such line is in the window.
- Crash. The newest report in `ux0:/data` is `psp2core-1794883633-0x0004f23abb-eboot.bin.psp2dmp` at 2026-11-16 20:47. The card holds 10 dumps and none of them is from 11-21, and the same count and newest timestamp held after the reboot trial on 11-22, so the event produced no report.
- The app process exiting and being relaunched is ruled out only for a relaunched app that got a log. It left no second start line, and a start with `sh_log_open()` failing prints `=== VitaSSHd starting, no writable log ===`, which is itself a line. A clean exit is also on the record: `vpk install -r` at 23:38:06 on 11-21 ended the app through the updater handoff and the line before the relaunch is `server thread ended, status 0x00000000`, so a designed exit and a relaunch are both visible and 19:36 shows neither. What is not ruled out: the same process sitting with a listener the kernel destroyed without ever reporting readable.

That last state is the one left standing, and it is the state the rebuild cannot reach. `on_incoming()` is the only thing that reports a failed `accept()`, `server_loop()` rebuilds only when `sh_listen_due()` says a failure was reported, and the only loop-level lines are `poll: loop stalled` (threshold-gated) and `address changed:` (change-gated, re-read every `POWER_TICK_US` 1 s by `refresh_ip()`). A listening socket torn down silently produces refused TCP, no `accept failed`, no `address changed`, no rebuild, and no line of any kind. **TASK-045** is that state.

### The one state that is explained, and it is not a defect

The boot the windows prove for that evening is 17:23:38..42, and the app's first line is 17:25:39 in minute 1 of that boot, so the title was launched somewhere between 17:24:38 and 17:25:39. For one to two minutes the device was up, answering ping, with nothing bound to 22 because nothing had been launched: the field report's exact shape, and the documented behavior of `scePowerRequestColdReset()`, which relaunches nothing. That is also the part of the evening the record cannot show, since the rotation at 00:15 destroyed the generation holding it.

### A different state that reproduces on demand and looks the same to a user

Four sessions open at once, from the workstation at 01:44 on 11-22:

- `nc -z 22` succeeds and `ping` answers at 0% loss while `ssh` is closed 47 ms after connecting with `Connection closed by <the Vita's address> port 22`. A user sees "the Vita answers ping but SSH is dead", which is the field report's shape, and it is not a refusal, so a port check says the listener is fine.
- Four clients stopped with SIGSTOP, which never read, wrote or closed, held all four slots for the 140 s observed with nothing reclaiming them. `src/` has no `setsockopt`, no `SO_KEEPALIVE` and no `SSH_OPTIONS_TIMEOUT`. `HANDSHAKE_TIMEOUT_S` reclaims slots that never authenticated and `WINDOW_STALL_S` applies to a running command, so an idle authenticated session whose peer disappeared without a FIN is held indefinitely; four of them is a self-inflicted outage that ends only when the sockets die or the app is relaunched, which is the report's "until I relaunched".
- `scripts/abandon_probes.sh` covers the client that sends a FIN (TASK-034). The client that does not is the complement and nothing covers it; **TASK-046** is that gap.
- This state is ruled out for 19:36 by its own log line: a capped listener logs `refused` and the window has none.

### Trials and remaining unknowns

- Real reboot trials: **1**, at 11:56 on 11-22, clean. `reboot now` was accepted and `reboot: issuing scePowerRequestColdReset()` is the last line of that generation. The app's next start line is 11:56:46 with the uptime field in minute 0, and that session's window puts the kernel boot in `11:55:48..11:56:48`. The workstation watch, in its own clock, saw the port stop answering 19 s after the reset was asked for, refuse TCP for 17 s, answer TCP at +36 s, and take a login with a command at +38 s. The full client sequence passed after the boot and the crash-report listing was unchanged at 10 files, newest 2026-11-16 20:47.
- How to read those two records together. The log dates the boot to a minute, not a second, and the watch counts polls at a nominal 1 s cadence with a couple of seconds of probe time in each, so neither is a stopwatch and the two clocks were never calibrated against each other. What can be said is the order and the shape, and both agree: the old app stopped answering, TCP was refused for a bounded window while the title sat unlaunched, and the icon press closed it, because `scePowerRequestColdReset()` relaunches nothing. The reset-to-boot gap the log narrows best is 3 to 7 s, from the reset line at 00:58:59 to the boot window of the session after it (00:59:02..00:59:06), and even that assumes the RTC's offset is the same on both sides of the reset, which is not measured.
- Three more runs of the same harness with `NO_REBOOT=1` exercised every stage but the reset; all passed.
- Whether the app exits on its own without leaving a dump: no evidence either way, and the record cannot produce any, because the app is the only thing that writes its own log.
- Whether the reported event was the home Vita at 19:36 on 11-21 at all. The boot the windows prove that evening is 17:23:38..42, the log begins at 17:25:39 (the app's launch, ~2 min after that boot), and everything the app logged before it was destroyed by the rotation at 00:15.
- Whether more reboot trials reproduce anything: 1 trial so far.

### Two gaps this investigation found, neither of which is the reported defect

**A silent window in the log means nothing.** `server_loop()` logs only on events: `poll: loop stalled` fires past a threshold, `address changed:` only when `refresh_ip()` sees a different address (called every `POWER_TICK_US` 1 s), and the listener's health lines all descend from `on_incoming()`. There is no heartbeat. An idle loop, a loop wedged inside a call, and a process that exited all leave the same file. That is why 19:36 cannot be decided and why the next such report cannot be decided either. **TASK-044** owns it.

**`cat` of a large file over exec is cut short by the stall guard about 1 time in 5.** Measured on the home Vita 2026-11-22: 5 of 25 pulls of a 746,560-byte log came back short (737,280 twice, 741,376, 483,328, 208,896 bytes, rc 255, `Read from remote host: Connection reset by peer`) and the server logged `stopped reading for 30 s; dropping the session` with `transport closed while output waited for room`. The rate was 1 of 5 with the link idle and 4 of 20 immediately after a 2 MB scp, so nothing separates load from the RF link stalling long enough to fire `WINDOW_STALL_S`. This is the guard doing what it was built to do; it is a hazard only for evidence gathering, and `scripts/probe_boot_trial.sh` now pulls by sftp, which moved the same bytes without a failure.

### Verification needed before any fix, and where each piece now lives

- More reboot trials with `scripts/probe_boot_trial.sh`, which records when the port went away, when TCP came back, when the banner answered and when a login ran, and pulls both logs and the crash-report listing before and after each trial. Each one costs a hand on the device. This stays here: 1 real trial so far, and nothing further was run after 2026-11-22 12:39.
- For the heartbeat gap: **TASK-044**.
- For the listener state left standing: **TASK-045**, whose device verification is a run that produces refused TCP with no `accept failed` line in the log, which is exactly the signature nothing here has yet produced.
- For the wedged peer: **TASK-046**, which is its own device question (whether to reclaim at all, and by what) rather than part of this one.
- Nothing here depends on the RAM-backed `/tmp` work, and nothing found here links the report to it: the scratch store was created at 11:56:46 in the trial boot and reported itself normally.
<!-- SECTION:NOTES:END -->

## Final Summary

<!-- SECTION:FINAL_SUMMARY:BEGIN -->
NOT REPRODUCED AND NO CAUSE ESTABLISHED. The report was the home Vita refusing TCP on 22 while answering ping, fixed by relaunching the app.

What the record shows. The two surviving log generations cover 2026-11-21 17:25:39 onward as ONE app session from 17:25:39 to 23:38:10 (569 lines, one `=== VitaSSHd starting`), with the reported 19:36 sitting inside a stretch that holds no lines at all. `scripts/log_boot_windows.py` dates the kernel boot from each line's uptime field to 17:23:38..42 on 11-21 and no session disagrees, so there was no reboot and no app restart in the surviving record; the silence is the device awake and idle, established from the kernel clock advancing 368 minutes against 22,118 s of wall time. Ruled out for 19:36 by the absence of their own log lines: reboot, suspend, refusal at the four-session cap, crash (newest dump on the card is 2026-11-16 20:47, unchanged after the trial), and a designed exit, which the same record prints as `server thread ended, status 0x00000000` for the 23:38 updater handoff.

What it does not show, and what was destroyed. `log_rotate()` keeps one generation and rotates only at `sh_log_open()`, so the boot the report describes -- refused TCP with ping alive for the minute or two after `scePowerRequestColdReset()`, which relaunches nothing -- falls in the window between the 17:23:38..42 boot and the 17:25:39 first line, in the generation the 00:15 rotation overwrote. That state is explained and is not a defect: nothing launches the title after a cold reset until someone presses the icon, which the one real trial reproduced exactly (17 s of refused TCP, closed by the press).

The state left standing is a listening socket the kernel destroyed while the app kept running: `on_incoming()` is the only thing that reports a failed `accept()`, so a listener that never becomes readable again yields refused TCP, no log line, and no rebuild. TASK-040 and TASK-041 both hang the rebuild off an accept failure, which is that state's missing event. One reboot trial was run (clean, full exec/sftp/scp sequence passed after the boot) plus three `NO_REBOOT=1` runs; more need a hand on the device and none were run after 2026-11-22 12:39.

Handed off, not implemented here: TASK-044 (no periodic liveness line, so a silent window in the log cannot be read), TASK-045 (the listener state above), TASK-046 (a peer that vanishes without FIN/RST holds one of four slots indefinitely -- four SIGSTOPed clients held all four for 140 s and reproduce the report's shape for a user).

Tools left behind: `scripts/log_boot_windows.py` (boot windows and both controls, used by the trial harness into boot-windows.txt) and `scripts/probe_boot_trial.sh`, whose log pulls now go by sftp with a `cat` fallback -- `cat` of the 746,560-byte log came back short 5 times in 25, cut by the 30 s stall guard, which is the guard working and a hazard only for evidence gathering.
<!-- SECTION:FINAL_SUMMARY:END -->
