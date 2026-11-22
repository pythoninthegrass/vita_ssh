---
id: TASK-019
title: >-
  Give the shell /dev/null, /dev/zero, /dev/urandom and a /tmp that behave like
  unix
status: To Do
assignee: []
created_date: '2026-11-17 03:38'
updated_date: '2026-11-22T00:14:00Z'
labels:
  - shell
  - path-layer
dependencies: []
documentation:
  - AGENTS.md
  - src/sftp_server.c
  - src/sh_path.c
modified_files:
  - src/sh_path.c
  - include/sh_path.h
  - src/sftp_server.c
  - src/vita_shims.c
  - CMakeLists.txt
priority: medium
ordinal: 43000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
Provide the standard shell paths /dev and /tmp without weakening the resolver's unknown-device behavior. /dev exposes null, zero, and urandom. /tmp is bounded, volatile scratch shared by vitasshd sessions; ur0 is persistent internal storage and is not a backing store. TASK-019.01 covers the shell and shared store, TASK-019.02 covers /dev, and TASK-019.03 exposes the same scratch files over SFTP.

The synthetic root is the precedent for paths that are not native devices. Linker wrapping can rewrite calls made inside libc, as the opendir double-translation bug showed; preserve the distinction between POSIX paths, native paths, and synthetic handles. SFTP's normalise_stat() flattens entries to plain files or directories, so /dev types must be handled before flattening. Mutations of /dev refuse honestly, and nothing introduces symlinks.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [ ] #1 cat /dev/null succeeds and prints nothing; grep PATTERN /dev/null exits 1 with no output; echo hi > /dev/null succeeds and creates no file anywhere.
- [ ] #2 ls -l /dev lists null, zero and urandom as character devices, over the shell and over sftp alike, and stat on them says so instead of reporting a regular file.
- [ ] #3 A file created in /tmp is readable for the rest of the session and is gone after a reboot; touch, ls, rm, cp and mv all work there with no per-command special casing.
- [ ] #4 ls / lists dev and tmp alongside the devices, so both are discoverable; env reports a TMPDIR pointing at /tmp.
- [ ] #5 Writing until /tmp is full produces a readable error naming /tmp, not a bare sceIo code and not a hang.
- [ ] #6 rm on a /dev path, mkdir inside /dev, and cd into a /dev file all refuse with a readable error and a nonzero exit.
- [ ] #7 Every path that is not /, /dev or /tmp still resolves exactly as before, including ENOENT for an unknown first component: these are the only synthetic names that exist.
<!-- AC:END -->
