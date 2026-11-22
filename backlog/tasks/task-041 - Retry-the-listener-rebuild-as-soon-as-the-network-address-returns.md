---
id: TASK-041
title: Retry the listener rebuild as soon as the network address returns
status: In Progress
assignee: []
created_date: '2026-11-19T22:25:00Z'
updated_date: '2026-11-22T21:22:00Z'
labels: []
dependencies:
  - TASK-040
references:
  - >-
    backlog/tasks/task-040 -
    Rebuild-the-SSH-listener-after-the-network-drops-and-returns.md
  - src/sh_listen.c
  - scripts/test_sh_listen.py
  - AGENTS.md
modified_files:
  - src/sh_listen.c
  - include/sh_listen.h
  - src/sshd.c
  - scripts/test_sh_listen.c
  - AGENTS.md
priority: medium
type: enhancement
ordinal: 76000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
TASK-040 rebuilds the SSH listener with a backoff of 0, then 500 ms doubling to a 30 s cap. While the network is down every retry fails with `network is not connected`, so the backoff climbs to the cap. When the address returns, the next retry can be up to 30 s away: in two of the three hotspot runs on the Vita (2026-11-19) the listener came back about 27 s after the address did, and a client that reconnects right away waits that long. Reset the backoff, and make a rebuild due now, when the address changes from none (`0.0.0.0`) to a usable one. The address is already re-read on the power tick and logged as `address changed: A -> B`. The schedule is the pure module `src/sh_listen.c`, host tested by `scripts/test_sh_listen.py` against a model; change the module and the model together. Device logs and addresses are in the device's sshd.log and CLAUDE.local.md, not here.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [x] #1 When the displayed address changes from none to a usable address while the listener is down, the next rebuild attempt is due immediately and the backoff restarts from its first step.
- [x] #2 The host test covers that event against the model over every short sequence, under ASan/UBSan, and the existing cases still pass.
- [x] #3 A rebuild still waits for the network to report connected and still never runs from the listener's poll callback.
- [ ] #4 AGENTS.md's listener rule records the new behavior and the device result: after a network loss and return, a new ssh connection gets its banner within a few seconds of the address returning.
<!-- AC:END -->

## Implementation Plan

<!-- SECTION:PLAN:BEGIN -->
1. `include/sh_listen.h` + `src/sh_listen.c`: add `sh_listen_address_returned(t, now_us)` — sets `backoff_us = 0` (the state `sh_listen_init()` and `sh_listen_accepted()` leave it in: the next failure is retried at once and the doubling sequence starts over) and, when the listener is down, `retry_at_us = now_us` so the pending attempt is due at once. When the listener is up it only restarts the backoff, so a listener that never noticed the outage is not left waiting on a stale capped wait. Still no I/O and no Vita APIs: the caller decides what "the address came back" means.
2. `scripts/test_sh_listen.c`: add `EV_ADDR_BACK` to the sweep alphabet (six kinds of event become seven) and mirror it in the model (`failures_in_a_row = 0`, and `retry_at = now` when down), plus a named test for AC1: cap the backoff, then the address returns — due at once, and the waits after it restart at the first step. `scripts/test_sh_listen.py` needs no change (same two sources).
3. `src/sshd.c`: name the no-address string `NO_ADDRESS "0.0.0.0"` (it is what `local_ip()` writes) and, in `refresh_ip()`, when the displayed address changes from none to a usable one, call `sh_listen_address_returned(&listener_health, sceKernelGetProcessTimeWide())`. `refresh_ip()` is the only place that sees both sides of the change, and both its call sites — the 1 s power tick and the rebuild path just before `listener_rebuild()` — want the same effect. AC3 holds because the rebuild is still only run from `server_loop()` behind `sh_listen_due()`, and `listener_rebuild()` still checks `net_connected()` first.
4. Host checks: `python3 -I scripts/test_sh_listen.py` (ASan/UBSan, 60 s cap), then `task build` for the cross-compiled apps.
5. Device run, then AGENTS.md (AC4): install with the server's own `vpk install -r` over ssh, force a network loss and return on the Vita, and read `sshd.log` for the gap between `address changed: 0.0.0.0 -> A` and `ready: ... (listener rebuilt)`, then confirm a new ssh connection gets its banner. Record the result in the listener rule, and the new event in the `test_sh_listen.py` line of the Build section.
Risk: the reset makes one extra immediate attempt when the rebuild that was already due fails (that attempt counts as the sequence's first failure and so is scheduled at wait 0). Bounded to one per address change, and the address is re-read at most once per power tick.
Device-run risk: the trigger for the outage is the Wi-Fi Turbo plugin's remote control (`netdown` / `icmtest`), and port 1339 is unreachable while the link is down, so the trigger has to bring the link back by itself — which is why `icmtest` (it falls back to `rejoin`) is the safer of the two. A manual trigger from the user is the fallback.
<!-- SECTION:PLAN:END -->

## Implementation Notes

<!-- SECTION:NOTES:BEGIN -->
Module, test and hook are in place; nothing committed yet.

- `sh_listen_address_returned()` added to `src/sh_listen.c` and `include/sh_listen.h`: `backoff_us = 0`, and `retry_at_us = now_us` when the listener is down.
- `scripts/test_sh_listen.c`: `EV_ADDR_BACK` joins the sweep alphabet (seven kinds of event, still every sequence up to seven) and is mirrored in the model; two named tests added, one for AC1 (capped backoff, then the address returns) and one for the address returning while the listener is up. `python3 -I scripts/test_sh_listen.py` passes.
- Negative control, because a test that cannot fail proves nothing: the same test compiled against a copy of the module with `sh_listen_address_returned()` stubbed to a no-op fails both named checks and diverges from the model at sequence length 3. The new cases are load-bearing.
- `src/sshd.c`: `NO_ADDRESS` names the string `local_ip()` writes when sceNetCtl has none, and `refresh_ip()` reports a none -> usable change into the schedule with `sceKernelGetProcessTimeWide()`.
- `task build` produced both VPKs; every `scripts/test_*.py` passes.

Remaining: AC4, the device run and the AGENTS.md rule and test line. `sh_console_log()` prefixes each line with `[mmm.nnn]` uptime, so the gap between `address changed:` and `ready: ... (listener rebuilt)` is measurable straight out of sshd.log.

Stopped with AC4 open, by Lance's choice: the only outage the plugin could produce was too short to make the run mean anything, and a longer one needs a hand at the device.

- AC1..AC3 checked. AC4 stays open: AGENTS.md records the behavior, the reason the call must not be dropped, and what is still unmeasured, but there is no device number yet.
- What the 2026-11-20 device run did establish: the build installed over ssh with `vpk install -r` (`promote package: 0x00000000`, running stamp confirmed as `sftp: server code built Nov 20 2026 16:35:05` in sshd.log), and the Wi-Fi Turbo plugin's `icmtest` on port 1339 dropped the link for about 6 s and rejoined itself (`address changed: 10.5.121.57 -> 0.0.0.0` then `0.0.0.0 -> 10.5.121.57` two seconds later). The listener never went down in that window, so the capped-backoff path was never entered and the banner arriving is not evidence for this change — it is a regression check that nothing else broke.
- To close AC4: Wi-Fi off in Settings (or a hotspot off) for at least ~75 s so the retries climb past 16 s to the 30 s cap, then the address returns, then read the gap from `address changed: 0.0.0.0 -> A` to `ready: ... (listener rebuilt, fd N)` in `ux0:/data/vitasshd/sshd.log` (each line carries an uptime stamp, so the subtraction is direct) and confirm a new ssh gets its banner. A probe that stamps a banner poll every 0.25 s is at `/private/var/folders/.../opencode/outage_probe.py`; it is scratch, not a repo script.
- Nothing committed. `git status` shows the five files above modified.

### Why AC 4 is still open, 2026-11-22

AGENTS.md's listener rule already carries the behavior and the dated device results, and it also records the one measurement AC 4 asks for as not yet made: the 2026-11-20 run used the Wi-Fi Turbo plugin's `icmtest`, which dropped the link for about 6 s and rejoined itself, so the retries never reached the 30 s cap and the listener never went down. The number wanted is the gap in sshd.log from `address changed: 0.0.0.0 -> A` to `ready: ssh any@<ip> -p 22 (listener rebuilt, fd N)`, and getting it needs a real outage of at least ~75 s (Wi-Fi off in Settings, or a hotspot switched off), which is a hand on the device. Nothing found in TASK-043 changes this: that investigation was about a listener that never reported an accept failure at all, which is TASK-045, not this path.
<!-- SECTION:NOTES:END -->
