---
id: TASK-046
title: Free a session slot held by a client that vanished without closing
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
  - src/sshd_session.c
  - >-
    backlog/tasks/task-012 -
    Answer-a-new-SSH-connection-instead-of-stalling-before-the-banner.md
  - backlog/tasks/task-043 - Investigate-SSH-listener-loss-after-reboot.md
  - docs/throughput.md
modified_files:
  - src/sshd.c
  - src/sshd_session.c
  - AGENTS.md
  - README.md
type: bug
ordinal: 84000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
SSHD_MAX_SESSIONS is four and a slot is held until the transport is seen to close. Measured on 2026-11-22: four peers stopped with SIGSTOP after login held all four slots for over 140 s while a fifth connection was refused with '4 sessions already open' and ping to the device stayed alive. src/ sets no SO_KEEPALIVE, no SSH_OPTIONS_TIMEOUT, and libssh sends nothing on an idle channel, so nothing in the stack ever learns the peer is gone. SIGSTOP is an approximation of the real case -- a process that dies sends a RST -- while a client that walks out of RF range leaves the socket half-open forever, which is the state this task is about.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [ ] #1 A session whose peer has been unreachable for a stated bound is detected and its slot freed, with a line in sshd.log naming the peer and a reason distinguishable from 'stopped reading for 30 s' and 'reclaimed ... no login within 30 s'.
- [ ] #2 A client that is slow but alive is not dropped: name the observable that separates it from a vanished peer and show it on a device, including a large download whose window stalls and an interactive shell left open.
- [ ] #3 The mechanism (SO_KEEPALIVE on the accepted socket, an SSH-level keepalive, or a read-side deadline) is chosen with its cost stated, including behavior when the device's own network drops for about a minute.
- [ ] #4 A host test covers whatever schedule is implementable without the platform; the device test is N-1 live sessions plus one vanished peer, and a fresh connection gets a slot within the stated bound.
- [ ] #5 AGENTS.md records the accounting rule beside the other session-slot rules, and the README's known issues state any bound that remains.
<!-- AC:END -->
