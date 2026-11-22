---
id: TASK-045
title: Notice a dead listener without waiting for an accept attempt
status: To Do
assignee: []
created_date: '2026-11-22T21:21:00Z'
labels:
  - network
  - device
  - observability
dependencies:
  - TASK-043
references:
  - src/sshd.c
  - src/sh_listen.c
  - scripts/test_sh_listen.py
  - scripts/probe_listener_state.sh
  - backlog/tasks/task-043 - Investigate-SSH-listener-loss-after-reboot.md
modified_files:
  - src/sshd.c
  - src/sh_listen.c
  - AGENTS.md
type: bug
ordinal: 83000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
The one state TASK-043 could not rule out for the 2026-11-21 report is a listening socket the kernel destroyed while the app kept running. on_incoming() is the only thing that reports a failed accept(), and server_loop() rebuilds only after sh_listen_due() says a failure was reported, so a listener that never becomes readable again produces refused TCP with ping alive, no 'accept failed' line, no rebuild, and no line of any kind. TASK-040 and TASK-041 both hang the rebuild off an accept failure, which is exactly the event this state does not produce. The loop needs a way to learn the listener is gone that does not depend on a client arriving.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [ ] #1 The loop learns, within a stated bound, that the listener is no longer usable, with no client involved. Record the mechanism chosen (a self-connect to the bound port, a sceNet socket-state query, a watchdog on the bind) and why the others were not used.
- [ ] #2 The check never runs from the listener's own poll callback, and the rebuild still goes only through listener_rebuild() behind sh_listen_due(), as TASK-040 requires.
- [ ] #3 If a self-connect is used: it takes none of the four session slots, does not trip the TASK-012 handshake reclaim, and its accepted end is closed without turning the listening fd into a drain loop -- accept stays one call per readable event.
- [ ] #4 A host test under ASan/UBSan covers the detection schedule over every short sequence of events against a model, beside scripts/test_sh_listen.py.
- [ ] #5 On a device: make the listener unusable with no client ever touching it, and show in sshd.log the detection and the rebuild, with the seconds from failure to a banner on a new connection. Record the number whether it is good or bad.
- [ ] #6 AGENTS.md's listener rule names the mechanism and carries the dated device result.
<!-- AC:END -->
