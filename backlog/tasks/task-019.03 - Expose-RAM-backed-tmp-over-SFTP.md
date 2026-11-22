---
id: TASK-019.03
title: Expose RAM-backed /tmp over SFTP
status: To Do
assignee: []
created_date: '2026-11-22T00:14:00Z'
labels:
  - sftp
  - path-layer
dependencies:
  - TASK-019.01
references:
  - src/sftp_server.c
  - scripts/smoke.sh
documentation:
  - AGENTS.md
  - README.md
parent_task_id: TASK-019
priority: medium
type: enhancement
ordinal: 80000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
SFTP users need access to the same volatile scratch files as shell users, without exposing the old persistent scratch directory. TASK-019.01 supplies the shared bounded filesystem and shell-visible paths. Upload failures must not look like successful replacements.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [ ] #1 SFTP root lists /tmp when available. Clients can list, stat, upload, download, create directories, rename within /tmp, and remove entries; a shell session immediately sees the same files and contents.
- [ ] #2 An over-quota upload fails visibly without replacing an existing destination or leaving staged data behind. A second session remains usable, and releasing space permits another upload.
- [ ] #3 On-device SFTP smoke covers /tmp and existing persistent-storage transfers, including a byte-identical round trip and unchanged cross-filesystem rename refusal. README documents SFTP scratch behavior and limits.
<!-- AC:END -->
