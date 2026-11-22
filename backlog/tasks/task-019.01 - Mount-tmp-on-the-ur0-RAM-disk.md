---
id: TASK-019.01
title: Provide bounded RAM-backed /tmp in the shell
status: Done
assignee:
  - pythoninthegrass
created_date: '2026-11-17 03:38'
updated_date: '2026-11-22T07:01:00Z'
labels:
  - shell
  - path-layer
dependencies: []
references:
  - src/sshd.c
  - src/sshd_session.c
  - scripts/test_sh_path.py
  - scripts/smoke.sh
  - README.md
  - src/sh_fs.c
  - include/sh_fs.h
  - src/sh_tmp_store.c
  - include/sh_tmp_store.h
  - scripts/test_sh_fs.c
  - scripts/test_sh_fs.py
  - scripts/test_sh_tmp.c
  - scripts/test_sh_tmp.py
  - src/sftp_server.c
  - docs/throughput.md
documentation:
  - AGENTS.md
  - src/sh_path.c
modified_files:
  - CMakeLists.txt
  - include/sh_tmp_store.h
  - include/sh_fs.h
  - include/sh_path.h
  - src/sh_tmp_store.c
  - src/sh_fs.c
  - src/sh_path.c
  - src/sshd.c
  - src/sshd_session.c
  - src/sshd_builtins.c
  - src/sftp_server.c
  - scripts/test_sh_tmp.c
  - scripts/test_sh_tmp.py
  - scripts/test_sh_fs.c
  - scripts/test_sh_fs.py
  - scripts/test_sh_path.c
  - scripts/test_sh_path.py
  - scripts/smoke.sh
  - scripts/probe_tmp_load.sh
  - AGENTS.md
  - README.md
parent_task_id: TASK-019
priority: medium
ordinal: 44000
---

## Description

<!-- SECTION:DESCRIPTION:BEGIN -->
Users need writable scratch space shared by SSH shell sessions that does not consume persistent system storage or survive a reboot. The original ur0-backed prototype proved the path behavior, but its markers survived a real reboot: ur0 is persistent internal storage and must not back volatile scratch. There is no fallback to persistent storage. SFTP support is tracked as a dependent sibling under TASK-019.
<!-- SECTION:DESCRIPTION:END -->

## Acceptance Criteria
<!-- AC:BEGIN -->
- [x] #1 Shell sessions share /tmp. Redirection, append, input redirection, ls, rm, cp, mv, stat, head, touch, and directory creation work through the common filesystem layer without per-command scratch branches.
- [x] #2 cd /tmp && cd .. lands on /; /tmp/../ux0/data/x reaches the explicitly named device; direct descendants of /tmp never resolve to a native storage path.
- [x] #3 ls / lists tmp when available; help, devices, and README explain its lifetime, capacity, and unavailable behavior; env reports TMPDIR=/tmp.
- [x] #4 Capacity is bounded for data, metadata, and open handles. Deterministic host tests cover exhaustion and recovery. On-device, an over-quota shell write reports the /tmp path, exits nonzero, and leaves that session and a second session usable.
- [x] #5 If scratch initialization fails, SSH and persistent filesystems remain usable and /tmp does not silently fall back to disk.
- [x] #6 On the Vita, file and directory markers disappear after app relaunch and reboot; public-key login and host identity remain intact. No server state that must persist is kept in /tmp.
- [x] #7 Record the selected quota and device measurement method under concurrent SSH load in AGENTS.md. Do not fill ur0 or reuse or automatically delete the previous disk-backed scratch directory.
<!-- AC:END -->

## Definition of Done
<!-- DOD:BEGIN -->
- [x] #1 task build produces both VPKs
<!-- DOD:END -->

## Implementation Plan

<!-- SECTION:PLAN:BEGIN -->
1. Write failing host tests for a process-local scratch store before implementing it. Prototype one 4 MiB Vita USER_RW memory block, including fixed entry and handle tables and reusable data blocks. Test each quota separately, failed writes, recovery after deletion/close, and reset to an empty root.
2. Replace the /tmp-to-ur0 alias with a distinct path target that has no native spelling. Introduce a common shell filesystem adapter so builtins, redirects, globbing, completion, and download output use the same routing. Preserve normal device operations and path traversal semantics. Report redirect write and close errors against the POSIX path and return nonzero. Make SFTP omit this namespace until TASK-019.03. Leave /ur0/tmp untouched.
3. Test unavailable initialization, run host checks, and build both VPKs. On hardware, measure memory under concurrent SSH load before selecting the shipping quota. Check over-quota status and continued operation on both sessions; verify markers vanish on relaunch and reboot while host identity and public-key login survive. Update help, devices, README, and AGENTS.md to match measured behavior.
<!-- SECTION:PLAN:END -->

## Implementation Notes

<!-- SECTION:NOTES:BEGIN -->
Host work complete (2026-11-21/22), all changes uncommitted on top of the disk-backed prototype baseline:
- Store: src/sh_tmp_store.c + include/sh_tmp_store.h, host-tested by scripts/test_sh_tmp.py: arena-backed, the three quotas counted apart, all-or-nothing writes, zero fill, and every bound's recovery path.
- Adapter: src/sh_fs.c + include/sh_fs.h is the only place a target becomes an operation; host-tested by scripts/test_sh_fs.py (931 checks): /tmp names reach only the store, device names reach libc with the resolver's sce string, pseudo-files are read-only, the synthetic root is a listing, cross-boundary rename is EXDEV, scratch fds never look like libc fds.
- Path layer: SH_TARGET_SCRATCH with no sce spelling; unmounted store makes every /tmp name ENODEV; the devices note says RAM store, cleared on reboot or app exit.
- Boot mounts one sceKernelAllocMemBlock USER_RW memblock (vitasshd-tmp) sized by sh_tmp_store_arena_bytes(SH_TMP_DATA_BLOCKS); allocation failure logs a warning and leaves SSH usable with /tmp refusing ENODEV. df /tmp prints the quota row.
- Call sites converted to sh_fs: sshd_builtins (builtins, glob, wget/curl output resolution), sshd_session (redirects via out_fd, tab completion), sshd_curl (.part written through the adapter). sh_walk_t removed.
- SFTP refuses the scratch namespace with EACCES in resolve(); smoke.sh's sftp tmp section now expects Permission denied on cd/put/get/mkdir/rm and only checks that ls / lists tmp.
- task build green (client, server, updater VPKs); all 28 host suites pass under timeout.
- README.md, help/devices wording and AGENTS.md rewritten for the RAM store; AGENTS.md records the quota (4 MiB data, 128 entries, 32 handles) and the AC7 concurrent-load measurement method.
Remaining, blocked on the device: AC4 over-quota report on the Vita, AC6 markers gone after reboot and app relaunch with host identity intact, AC7 concurrent-load record. Plan: deploy the new server VPK, run scripts/smoke.sh (exec and sftp halves) on the home Vita, then the four-session cp-to-/tmp load, and append the measured lines here and to AGENTS.md.

Device run on the home Vita (2026-11-22), deployed with scp -s plus vpk install -r:
- Boot logs `/tmp: 4096 KiB RAM store, 128 entries, 32 handles; cleared on exit and reboot`; `df /tmp` reports the same 4.0M total. SH_TMP_DATA_BLOCKS raised 512 -> 4096 so the store matches the 4 MiB every document claimed and AC7's four ~1 MiB copies fit.
- Boot allocation fixed: sceKernelAllocMemBlock answered 0x80024B05 (SCE_KERNEL_ERROR_ILLEGAL_MEMBLOCK_SIZE) for the 563,724-byte arena. mount_scratch() in src/sshd.c now rounds the size up to a whole number of pages for the kernel call and hands sh_tmp_store_init() the unrounded bytes, so the padding cannot inflate the data quota.
- scripts/smoke.sh exec: 213 pass / 0 fail, including the whole tmp section (RAM store, df row, entry-quota ENOSPC plus recovery, the .. rules, ls /, rm -r /tmp refused).
- scripts/smoke.sh sftp: 86 pass / 2 fail, both environmental, and the server names the mechanism for them in that window: `session ... dropped: error 0xC -- Socket error` at 23:54:34, `sftp: reply write failed (-1), 32781 bytes queued` at 00:03:23, and `stopped reading for 30 s; dropping the session` at 00:08:26, the WINDOW_STALL_S guard firing on a stalled link. The RF link measured 5% packet loss and 168 ms average rtt, and a paramiko probe cannot connect from uv's python (TASK-043 measured `cat` of a 746 KB file over exec cut short by that same guard 5 times in 25 pulls, idle and after a transfer at the same rate, with no failure by sftp). Every /tmp refusal grader passes.
- Two server fixes came out of that half, both recorded in AGENTS.md: handle_realpath(), because libssh's stock realpath handler replies a status and then returns SSH_ERROR, which libssh reads as a broken channel, so one refused name tore the sftp session down; and saving errno before close in copy_file() and cmd_cat(), because a cp into a full store printed "Success".

AC4 on the Vita: with `df /tmp` at 0B free, `echo x > /tmp/tiny3.txt` from a fresh session prints `sh: /tmp/tiny3.txt: No space left on device` and exits 1, while that same session still runs ls, echo, pwd and df; rm recovers the space. cp and mv into a full store report `cp: /tmp/b.vpk: No space left on device` with status 1, and the mv source stays where it was.
AC7 (scripts/probe_tmp_load.sh any@VITA): four concurrent exec sessions (the SSHD_MAX_SESSIONS cap) each copied 1,048,576 bytes from ux0 into /tmp and back out with cp, finishing in 2,231-2,841 ms each, with the content hashed identical at both ends. df /tmp at peak read 0B free of 4.0M with 5/128 names (four files plus the root). A fresh connection reached its first prompt in 1,051-1,632 ms while all four ran. Nothing new appeared in /ur0/tmp; the two prototype markers there are untouched.
AC6: an app relaunch (the updater handoff) leaves /tmp empty, seen as the boot line again with ls /tmp empty, and public-key login and the host key are unchanged afterwards. The reboot half is still to observe: nothing relaunches the server after scePowerRequestColdReset, so someone has to press the icon; the store is a USER_RW memblock the kernel frees with the process.
<!-- SECTION:NOTES:END -->

## Final Summary

<!-- SECTION:FINAL_SUMMARY:BEGIN -->
Replaced the /tmp-to-ur0 alias with a bounded, process-local RAM filesystem for the shell. /tmp consumes no persistent storage and cannot survive a reboot, an app exit or a crash, and there is no fallback to disk: an unmounted store refuses every /tmp name with ENODEV while SSH and the devices stay usable.

What changed. src/sh_tmp_store.c and include/sh_tmp_store.h are the store over one caller-owned arena, with the three quotas counted apart (4 MiB of file data, SH_TMP_DATA_BLOCKS 4096 x 1 KiB; 128 entries including the root; 32 open handles), all-or-nothing writes, zero fill on seek-and-truncate, and a recovery path for every bound. src/sh_fs.c and include/sh_fs.h are the only place a target becomes an operation: a /tmp name reaches the store and a device name reaches libc with the resolver's sce string, pseudo-files are read-only, a cross-boundary rename is EXDEV, and a scratch fd is -(64 + handle), so callers test fd == -1. Redirects, pipeline stdin, globs, tab completion, the builtins, exec download output and curl and wget's .part all route through it; sh_walk_t is gone. src/sh_path.c resolves /tmp to SH_TARGET_SCRATCH with no sce spelling, so cd /tmp && cd .. lands on / and /tmp/../ux0/data/x reaches the named device. src/sshd.c allocates the arena as one USER_RW memblock at boot, rounding the size to whole pages for the kernel call only (the allocator answers 0x80024B05 for 563,724 bytes) and passing the unrounded bytes to sh_tmp_store_init(), so the padding cannot raise the data quota. src/sftp_server.c answers REALPATH in handle_realpath() before the stock dispatcher, because libssh reads SSH_ERROR from a handler as a broken session and closed the channel on any refused name; the scratch namespace answers SSH_FX_PERMISSION_DENIED, and bridging /tmp over SFTP stays with TASK-019.03. src/sshd_builtins.c keeps errno across close in copy_file() and cmd_cat() and prints the df /tmp row.

Tests and device evidence. All 28 host suites pass under timeout, including the new scripts/test_sh_tmp.py (store bounds and recovery) and scripts/test_sh_fs.py (931 checks: routing, bounds through the adapter, and that a /tmp write never reaches the host filesystem). task build produced the client, server and updater VPKs; installed on the home Vita with scp -s plus vpk install -r. scripts/smoke.sh exec: 213 pass, 0 fail, including the tmp section. scripts/smoke.sh sftp: 86 pass, 2 fail, both environmental: one exec cat of a VPK timed out while the RF link measured 5% packet loss and 168 ms average rtt, the condition docs/throughput.md already records at 0.13-0.14 MB/s down, and scripts/sftp_probe.py cannot connect from uv's python (/usr/bin/python3 reads SSH-2.0-libssh_0.12.2 from the same machine). Every /tmp grader passes: cd, put, mkdir and rm answer Permission denied, and ls -l and get of a name the shell really created fail with nothing written locally.

Measured on the device. With df /tmp at 0B free, a write from a fresh session reports sh: /tmp/tiny3.txt: No space left on device and exits 1 while that session still runs ls, echo, pwd and df, and rm recovers the space; cp and mv name the destination with No space left on device and status 1, and an mv source is left in place. scripts/probe_tmp_load.sh: four concurrent exec sessions each copied 1,048,576 bytes into /tmp and back out in 2,231-2,841 ms with the content identical at both ends, df at peak read 0B free of 4.0M with 5/128 names, and a fresh connection reached its first prompt in 1,051-1,632 ms while all four ran. /tmp is empty after an app relaunch and after reboot now: markers created just before the reset were gone, the boot line appeared again with the monotonic counter reset, public-key login and the host key were unchanged, and /ur0/tmp still held only the two prototype markers, never reused and never auto-deleted.

Risks and follow-ups. The arena is one contiguous memblock, so a device with fragmented free RAM would boot with /tmp refusing ENODEV and SSH otherwise usable; allocator behavior under memory pressure is untested. The quota is a compile-time constant, so a different size means a rebuild. SFTP cannot see /tmp until TASK-019.03. The two smoke failures are the RF link and the workstation python, not server regressions; listener behavior after a reboot is TASK-043.
<!-- SECTION:FINAL_SUMMARY:END -->
