---
id: TASK-044
title: Log a periodic liveness line from the server poll loop
status: To Do
assignee: []
created_date: '2026-11-22T21:21:00Z'
labels:
  - network
  - device
  - observability
dependencies: []
references:
  - src/sshd.c
  - backlog/tasks/task-043 - Investigate-SSH-listener-loss-after-reboot.md
  - scripts/log_boot_windows.py
modified_files:
  - src/sshd.c
  - AGENTS.md
type: enhancement
ordinal: 82000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
Every sh_console_log() call in src/sshd.c is event-driven: 'poll: loop stalled' is threshold-gated and 'address changed:' only fires when refresh_ip() sees a change on the 1 s power tick. A quiet device therefore logs nothing at all, and a gap in sshd.log cannot be read. In TASK-043 a six-hour stretch with no lines turned out to be the device awake and idle, established only afterwards by reconstructing the kernel clock's advance from the uptime field -- which the log's own format dates to a 60 s bucket per line. A periodic line makes silence mean something specific, and it is what would have settled that report in one read.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [ ] #1 server_loop() writes one liveness line per bounded interval while the loop is running, naming the interval, the sessions open, and whether the listener is believed up.
- [ ] #2 The line appears at most once per interval however fast the loop spins, and a suspend longer than the interval does not make it burst on wake.
- [ ] #3 The interval is a named constant beside POWER_TICK_US, and AGENTS.md's log rules say what a gap longer than the interval now means.
- [ ] #4 On a device: an idle stretch of at least 20 min with no other traffic shows the line, and the bytes the line adds per day are recorded against LOG_MAX_BYTES (256 KiB) so the rotation does not shorten the retained history below a working day.
- [ ] #5 task build produces both VPKs and the existing host tests still pass.
<!-- AC:END -->
