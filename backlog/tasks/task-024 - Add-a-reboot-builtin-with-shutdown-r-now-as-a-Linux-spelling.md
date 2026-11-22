---
id: TASK-024
title: 'Add a reboot builtin, with shutdown -r now as a Linux spelling'
status: In Progress
assignee:
  - Lance
created_date: '2026-11-17 05:14'
updated_date: '2026-11-22T21:22:00Z'
labels:
  - shell
  - builtin
  - power
  - safety
dependencies: []
references:
  - src/sshd.c
  - src/sshd_session.c
  - include/vpk_update.h
  - docs/vcmd.md
  - 'https://github.com/devnoname120/vitacompanion'
documentation:
  - AGENTS.md
  - docs/vcmd.md
modified_files:
  - src/sshd_builtins.c
  - src/sshd.c
  - src/sshd_session.c
  - src/sftp_server.c
  - src/sh_shutdown_args.c
  - src/sh_reboot.c
  - include/sshd.h
  - include/sftp_server.h
  - include/sh_shutdown_args.h
  - include/sh_reboot.h
  - CMakeLists.txt
  - README.md
  - docs/vcmd.md
  - AGENTS.md
  - scripts/test_sh_shutdown_args.c
  - scripts/test_sh_reboot.c
priority: medium
ordinal: 55000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
Add 'reboot' to the server shell, with 'shutdown -r now' as a Linux-shaped spelling in front of it. This is the verb that turns "ssh in and fix it" into "ssh in and recover a wedged device" -- the case where the network stack or a plugin has hung and only a reset clears it. vitacompanion has it and it is the most-used command there.

Nothing about the API is hard. The whole task is ordering a reset against channel teardown while forbidden from sleeping.

API. scePowerRequestColdReset() is in USER psp2/power.h (line 160) and ScePower_stub is already linked (CMakeLists.txt:217). Add no libraries. Note for whoever wastes time on this: the public stub exports no shutdown or power-off -- the only scePowerRequest* calls are ColdReset, Standby, Suspend, DisplayOff, DisplayOn. So reboot is the only reset that exists; do not go looking for scePowerRequestShutdown, and do not substitute scePowerRequestSuspend, which suspends rather than resets and will not clear a wedged network stack. Whether ColdReset is permitted from an unsigned app is UNVERIFIED -- if it returns an error code, report the code and stop; do not fake success.

NO PROMPT, AND NONE IS POSSIBLE. Do not implement an interactive "are you sure?" and do not try to. A builtin's stdin is a bounded buffer loaded in full before the command runs (`sh_stdin_t`, from `cmd < FILE`, TASK-015.01), and a read that finds nothing returns end-of-input at once, so no builtin ever waits for a keystroke. The line editor consumes channel bytes as commands, and mid-command reads from the channel do not exist. That is a rule of the design, not a gap to fill: waiting on a human keystroke is an unbounded wait inside the server's single poll loop, the exact thing vcmd's five-second deadline exists to avoid. A future interactive stdin would need its own deadline design before a prompt became possible. Both verbs are non-interactive end to end, exactly like 'sudo reboot': 'ssh host "reboot now"' over a socket with no tty must work and exit 0.

SYNTAX. Two verbs, one engine. 'reboot' is this shell's own verb; 'shutdown' is a compatibility front-end over the same code, the same shape as TASK-017.03's 'wget as a frontend over the curl engine'. Give 'shutdown' its own row in builtins[] (alphabetically between 'rmdir' and 'stat') so it shows in 'help' and 'which shutdown' reports shell builtin -- a hidden alias is a rumor, not a command.

  reboot now         reset as soon as the sessions have flushed -- seconds, as immediate as sudo reboot
  reboot +90         reset ninety seconds out
  reboot cancel      abort a pending scheduled reset
  shutdown -r now    identical to 'reboot now'
  shutdown -r +90    identical to 'reboot +90'
  shutdown -c        identical to 'reboot cancel'

Parsing rules, and why they are strict:
  - '-r' is the only action 'shutdown' implements. Anything meaning stop-instead-of-reboot -- '-h', '-P', '-H', '-p', 'halt', 'poweroff' -- is refused with the reason above, and must never reboot.
  - A time argument is required by both verbs, which matches 'shutdown -r' with no time failing on Linux.
  - Unknown or unimplemented flags are refused BY NAME, not ignored. Accepting 'shutdown -r now --force' and quietly dropping --force is the same lie as '-h' rebooting. Where a flag has an honest mapping, map it: '-t N' is what '+N' already is, and '-k' (warn-only) is what scheduling already does -- so neither needs separate machinery.
  - DELIBERATE DIVERGENCE FROM LINUX, keep it and say so: bare 'reboot' does not reset, it prints a usage error. On Linux 'reboot' alone reboots because sudo/root is the gate; there is no sudo in front of this shell -- the ssh login IS the authentication -- so the command line is the only friction between a mistyped line and a device reset. Put that in the usage line and the README, so a Linux user is not quietly surprised the first time.

The broadcast Linux's shutdown sends to logged-in users is the warn-all-sessions requirement below; that is why '-k' needs no extra code.

This also converges with the implementation instead of fighting it: the reset is already deferred behind a deadline the poll loop watches (below), so a delay costs one number rather than new machinery -- and it buys the operation people actually want, "reboot in a minute" so a transfer can finish. When scheduling, report how many sessions are connected, because all of them go down with it.
Rejected for the record: a required literal 'confirm' word. It reads as a dialogue this shell cannot have, and as a safety device it is weaker than it looks -- shell history replays the whole line, argument included, so it never stopped a replay, only a mistyped verb. The guards below are what actually catch a mistake, because they look for evidence of a reason to hesitate instead of for a word to be typed.

THE DESIGN PROBLEM, solve this first. Do not call scePowerRequestColdReset() inline from the builtin. The client has to receive the message plus exit-status 0, EOF and a channel close before the SoC resets, and a builtin may not sleep to buy that time -- AGENTS.md is explicit that a running command never blocks, and it also warns that tearing the transport down early makes the client's ssh exit 255, so a script reads a successful reboot as a failure. The working shape is: the builtin records intent (a process-global volatile flag plus a deadline), the command returns, and the server loop issues the reset once the pending sessions have finished flushing or the deadline arrives. Reuse the pacing that already exists for exec output (chan_write_raw(), wait_for_room(), sh_session_pump()) rather than inventing a flush, and follow the exit-status-then-close sequence already at src/sshd_session.c:1475-1502.
  TRAP: 'quit_requested' (src/sshd.c:90) looks like exactly the flag to copy -- it is the server loop's condition at :543 -- but it is never assigned anywhere in the tree. It is vestigial. The real exit path is 'if (start_pressed()) { sh_console_log("START held: stopping"); break; }' at src/sshd.c:583-586. Build a real flag; do not rely on that one, and treat noticing it as a separate cleanup, not part of this task.

Guard every path that can lose something, each with its own message naming what it found. The guards do the safety work the rejected magic word was pretending to do, because a staged update or an in-flight transfer is evidence, and a typed word is not.
  - A staged update. If VPK_UPDATE_READY exists, or anything lives under VPK_UPDATE_ROOT (include/vpk_update.h is the path contract), refuse: resetting between stage and promote leaves a stage and a one-shot ready marker in a state that contract does not describe.
  - Low battery. scePowerIsLowBattery() is already used at src/sshd.c:599. A device that dies mid-boot is the one failure you cannot recover remotely, so refuse on low battery and say why. A documented override is acceptable; silence is not.
  - An in-flight SFTP transfer. Investigate whether the server can cheaply tell (sftp sessions are tracked via sh_sftp_pump()/sh_session_pump()). If it can, warn or refuse; if it cannot, record that in docs/vcmd.md and do not pretend the case is handled -- an interrupted write is exactly how silent corruption like TASK-022 appears.
  Refusals apply to 'now'. For '+90' they are warnings instead, because the delay may be exactly what resolves them.

Log the intent BEFORE resetting: sh_console_log() with the requesting peer and the mode as typed ('shutdown -r +90' and 'reboot +90' are different lines to a reader afterwards), so that if the console does not come back there is a line in sshd.log saying what was asked and by whom. After a reboot that fails to boot, that line is the only evidence anyone will have.

Warn everyone, not just the asker. All connected sessions get a line saying a reset is coming and roughly how long they have -- at schedule time for '+N', and again shortly before the reset. One reset for N sessions.

The message must say the device will not come back on its own. This server is an app, so nothing relaunches it after a reboot -- someone has to press the icon. Say that in the command's own output and in README, because the alternative is a user staring at a dark livearea concluding they bricked a device they only asked to reboot.

Register both rows in builtins[] in alphabetical position: 'reboot' between 'pwd' and 'rm' (after 'quit' if TASK-023.04 landed first), 'shutdown' between 'rmdir' and 'stat'.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [ ] #1 'reboot now' resets the console with no prompt and no tty, driven as a single scripted 'ssh host "reboot now"', and the client exits 0 -- verified on a device.
- [ ] #2 Bare 'reboot' neither prompts nor resets: it prints a usage line saying what would happen and when, and states that it deliberately does not act with no argument.
- [ ] #3 'reboot +90' resets about ninety seconds later and 'reboot cancel' aborts it before then, verified on a device.
- [ ] #4 The client receives the full message plus exit-status 0 and a clean channel close -- ssh exits 0, not 255 -- verified against a scripted invocation.
- [ ] #5 Every other connected session prints the warning before the reset, and scheduling reports how many sessions are connected; verified with two simultaneous sessions.
- [ ] #6 The intent is in sshd.log with the requesting peer and the spelling as typed, before the reset happens, verified by reading the log after the device is back.
- [ ] #7 A staged update under VPK_UPDATE_ROOT blocks 'reboot now' with a message naming what it found, verified by staging one and not promoting it; for '+90' the same condition warns rather than refuses.
- [ ] #8 Low battery is refused with the reason, and any override is documented rather than silent.
- [ ] #9 The interrupt behavior of an in-flight SFTP transfer is investigated and the finding is recorded in docs/vcmd.md either way.
- [ ] #10 'shutdown -r now' behaves identically to 'reboot now', verified on a device; it has its own builtins[] row, appears in 'help', and 'which shutdown' reports shell builtin.
- [ ] #11 'shutdown -h now' refuses with the no-power-off reason and does NOT reboot, verified on a device, as do '-P', '-p', 'halt' and 'poweroff'.
- [ ] #12 'shutdown -c' cancels a scheduled reset, verified on a device.
- [ ] #13 An unimplemented flag is refused by name rather than silently ignored, verified with at least one example such as '--force'.
- [ ] #14 The command's own output and README state that nothing relaunches the server after the reset and the app must be started by hand.
- [ ] #15 help lists both verbs with their usage, builtins[] stays alphabetically sorted, and task build is clean.
<!-- AC:END -->

## Implementation Plan

<!-- SECTION:PLAN:BEGIN -->
# Plan (2026-11-20, after reading the current tree)

## Shape
Two thin frontends over one engine, like wget over the curl engine: 'reboot' and 'shutdown' parse, then both call the same arm/cancel path in sshd_builtins.c. Two pure, host-tested modules carry the logic; everything that touches libssh or scePower stays in the server files.

## New files
1. include/sh_shutdown_args.h + src/sh_shutdown_args.c - the argument parser, no Vita APIs.
   sh_shutdown_parse(int is_shutdown, argc, argv, sh_reboot_args_t *a, char *msg, size_t msglen)
   -> 0 armed, 1 usage (msg empty), -1 refusal with msg. Verb = NOW | AT(delay_s) | CANCEL, plus force_battery.
   reboot: 'now' | '+N' | 'cancel' | '-f'; bare 'reboot' = usage that says it deliberately does nothing.
   shutdown: requires '-r' (or '-c'); maps '-k' and '-t N' to what scheduling already does; refuses '-h' '-P' '-H' '-p' 'halt' 'poweroff' with the no-power-off reason; refuses any other flag BY NAME.
2. include/sh_reboot.h + src/sh_reboot.c - the schedule, sh_listen.c's shape: init/arm/cancel/state/take_warn/enter_closing/due_to_fire, all taking now_us, no I/O and no Vita APIs. WARN_BEFORE_US 5 s, FLUSH_GRACE_US 5 s.
3. scripts/test_sh_shutdown_args.{c,py} and scripts/test_sh_reboot.{c,py} - ASan/UBSan host tests, run under timeout, written first (TDD). test_sh_reboot sweeps every sequence of events against a model, like test_sh_listen.py.

## Touched files
4. src/sshd_builtins.c - cmd_reboot, cmd_shutdown, reboot_run(s, tool, args, typed): guards then arm. Guards, refusal for 'now' and warning for '+N': staged update (stat VPK_UPDATE_READY, then any entry under VPK_UPDATE_ROOT; no override), low battery (scePowerIsLowBattery, override '-f', documented), in-flight sftp (sh_server_transfer_pending()). sh_console_log the intent with the peer and the words as typed BEFORE anything else prints. Prints the session count and that nothing relaunches the app. Rows: reboot between pwd and rm (TASK-023.04 has not landed, so no quit row yet), shutdown between rmdir and stat.
5. src/sshd.c - static volatile sh_reboot_t; the loop step after dopoll: take_warn -> broadcast, due -> enter_closing + broadcast + sh_session_request_exit(sh, 0) on every slot, then fire when no sessions are left or the grace expired. scePowerRequestColdReset() ONLY here, never inline in a builtin; if it returns, log the code and stop, no retry. Exports for the builtins: sh_server_reboot_arm/cancel/closing, sh_server_session_count, sh_server_broadcast, sh_server_transfer_pending.
6. src/sshd_session.c - a bounded per-session notice the pump drains at the top of its pass, so a broadcast reaches every client through the paced chan_write path and lands before the exit-status/close sequence. The exec branch treats sh_server_reboot_closing() like sh_vpk_pending(): wait for the client's channel close before the slot is freed, which is what makes scripted 'ssh host "reboot now"' exit 0.
7. include/sftp_server.h + src/sftp_server.c - sh_sftp_transfer_pending(): an open file slot or queued reply bytes. AC 9's answer is that it can be told cheaply.
8. include/sshd.h - the new declarations. CMakeLists.txt - the two new server sources. README.md - both verbs in the command list and a section saying nothing relaunches the server after a reset. docs/vcmd.md - the guards and the sftp finding. AGENTS.md - the two new host tests in the list.

## Risks
- scePowerRequestColdReset() from an unsigned app is UNVERIFIED: report the returned code and stop rather than faking success (device run).
- A builtin that never yields (grep over a huge file) delays the reset past the grace, because the loop cannot reach the fire path until the command returns; the yielding walkers stop because request_exit sets the flag sh_session_interrupted() reads. Document it.
- Device runs (AC 1,3,4,5,6,7,8,10,11,12) need the home Vita; the host tests cover the parser and the schedule only.
<!-- SECTION:PLAN:END -->

## Implementation Notes

<!-- SECTION:NOTES:BEGIN -->
## Implemented 2026-11-20 -- host-verified, device run outstanding

Code: `src/sh_shutdown_args.c` + header (the parser), `src/sh_reboot.c` + header (the schedule), `cmd_reboot`/`cmd_shutdown` and `reboot_run()` with the three guards in `src/sshd_builtins.c`, `reboot_step()` and the only `scePowerRequestColdReset()` call in `src/sshd.c`, the per-session notice queue drained by `sh_session_pump()` plus the exec close-wait in `src/sshd_session.c`, `sh_sftp_transfer_pending()` in `src/sftp_server.c`, declarations in `include/sshd.h` and `include/sftp_server.h`, the two new sources in `CMakeLists.txt`. Docs: README command list and the reboot/shutdown paragraphs, the `docs/vcmd.md` section answering AC 9, and AGENTS.md (host-test list, server source list, and a new platform rule that the reset is issued by the loop).

Host-verified: both new suites pass under `timeout`, and `task build` produces both VPKs with no compiler warnings. That covers AC 13 and 14 outright and the parser half of 10 and 11; the device run covers AC 1, 3, 4, 5, 6, 7, 8, 10, 11, 12 and the `help` half of 15. No box is checked until the device run.

Two decisions worth keeping:
- `hold` in `sh_session_pump()` is `sh_vpk_pending() || (!s->shell && sh_server_reboot_pending())`. The first cut made it close a *shell* session whenever a reset was merely armed, so `reboot +90` would have hung up every session that finished a command inside the ninety seconds. A shell is now closed only through `exit_requested`; only an exec session takes the close-wait, which is what makes scripted `ssh host "reboot now"` exit 0.
- The staged-update guard refuses on `VPK_UPDATE_READY` alone and only warns on leftover staging directories, because `sshd_updater.c` keeps the stage and `result.txt` after a successful promote on purpose, so leftovers without the marker are not evidence of an unfinished install.

What the device run still has to answer: whether the public ScePower stub lets an unsigned app reset (the code logs the returned code and clears the plan rather than retrying, so the log line says it either way); whether the 5 s flush grace is enough for a large `cat` to reach the client before the reset; and whether `+90` lands within a poll pass of ninety seconds.

### Device evidence from 2026-11-22 11:56, and what it does not settle

The TASK-043 reboot trial drove `scripts/probe_boot_trial.sh`, whose reboot step is exactly AC 1's scripted invocation: `/usr/bin/ssh <vita> 'reboot now'` from a script, no tty. It reset the device. The client received the full three-line message (`reboot: the device resets as soon as the sessions have closed.` / `1 session(s) connected; every one of them goes down with it.` / `Nothing restarts the server after the reset: someone has to press its icon on the Vita.`) followed by `Connection to <the Vita's address> closed by remote host.`, the previous log generation ends with `reboot: issuing scePowerRequestColdReset()`, and the next app session starts with the cold-boot lines at uptime minute 0. So the public ScePower stub does let an unsigned homebrew title cold-reset the SoC, which is the first question the notes above said the device run had to answer. AC 6's log line is answered with it, and AC 14's statement is what the client was shown.

What it does not settle: the harness captured the client's output but not its exit status, so AC 4's `ssh exits 0, not 255` is still unverified even though the close looked clean; AC 5's warning to a second session, AC 3's `+90` and `cancel`, AC 7's staged-update guard, AC 8's battery guard, AC 10's `shutdown -r now`, AC 11's four power-off spellings and AC 12's `shutdown -c` had no device run. The harness change needed for AC 4 is one line: record `$?` from the reboot command into reboot.txt.
<!-- SECTION:NOTES:END -->
