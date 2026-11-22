---
id: TASK-043
title: Investigate SSH listener loss after reboot
status: To Do
assignee: []
created_date: '2026-11-22T00:14:00Z'
labels:
  - network
  - device
dependencies: []
references:
  - src/sshd.c
  - scripts/smoke.sh
  - docs/turbo-wifi.md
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
- [ ] #1 Capture and compare post-reboot app, network, and listener state before a client attempt and after any failure; note client outcomes, log chronology, and whether a crash report exists.
- [ ] #2 Record a supported cause or a bounded non-reproduction with trial count and remaining unknowns. Distinguish process exit, lost listener, and a connection-only failure; do not infer cause from timing.
- [ ] #3 If a defect is isolated, record the evidence and the targeted verification needed to establish a fix. Do not depend on or block the RAM-backed /tmp work absent evidence linking it.
<!-- AC:END -->
